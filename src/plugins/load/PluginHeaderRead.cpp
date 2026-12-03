#include "PluginHeaderRead.h"

#include <cctype>
#include <cmath>
#include <algorithm>
#include <filesystem>
#include <string_view>
#include <vector>

#include "../../platform/text/Encoding.h"
#include "../schema/parser/Diagnostics.h"
#include "../schema/parser/Parser.h"
#include "../schema/sidecar/StationSidecar.h"
#include "../schema/sidecar/TrainSidecar.h"
#include "ModelFolderPbrScan.h"
#include "PluginPaths.h"
#include "../schema/PluginSchema.h"
#include "../schema/Rs1PluginConvert.h"

namespace rs::legacy_plugin {

namespace {

constexpr std::string_view kHeaderBlockName = "PluginHeader";

bool IsIdentifierChar(char ch) {
    const unsigned char uch = static_cast<unsigned char>(ch);
    return std::isalnum(uch) != 0 || ch == '_' || uch >= 0x80;
}

// posが文字列・コメントの始まりなら、その終わりの次の位置を返す。そうでなければposを返す。
std::size_t SkipStringOrComment(const std::string& text, std::size_t pos) {
    const std::size_t size = text.size();
    if (text[pos] == '"') {
        std::size_t i = pos + 1;
        while (i < size && text[i] != '"') i += (text[i] == '\\' && i + 1 < size) ? 2 : 1;
        return i < size ? i + 1 : size;
    }
    if (text[pos] == '/' && pos + 1 < size && text[pos + 1] == '/') {
        const std::size_t newline = text.find('\n', pos);
        return newline == std::string::npos ? size : newline + 1;
    }
    if (text[pos] == '/' && pos + 1 < size && text[pos + 1] == '*') {
        const std::size_t close = text.find("*/", pos + 2);
        return close == std::string::npos ? size : close + 2;
    }
    return pos;
}

// ファイルの更新日時と大きさ。無ければfalse。
bool ReadFileStamp(const std::filesystem::path& path, std::int64_t& writeTime, std::uint64_t& size) {
    std::error_code ec;
    const std::filesystem::file_time_type time = std::filesystem::last_write_time(path, ec);
    if (ec) return false;
    const std::uintmax_t bytes = std::filesystem::file_size(path, ec);
    if (ec) return false;
    writeTime = static_cast<std::int64_t>(time.time_since_epoch().count());
    size = static_cast<std::uint64_t>(bytes);
    return true;
}

} // namespace

std::size_t FindPluginHeaderEnd(const std::string& utf8) {
    const std::size_t size = utf8.size();
    int depth = 0;
    bool inHeader = false;
    std::size_t i = 0;
    while (i < size) {
        const std::size_t skipped = SkipStringOrComment(utf8, i);
        if (skipped != i) {
            i = skipped;
            continue;
        }
        const char ch = utf8[i];
        if (ch == '{') {
            ++depth;
        } else if (ch == '}') {
            --depth;
            if (inHeader && depth == 0) return i + 1;
        } else if (depth == 0 && !inHeader && IsIdentifierChar(ch)) {
            std::size_t end = i;
            while (end < size && IsIdentifierChar(utf8[end])) ++end;
            inHeader = std::string_view(utf8).substr(i, end - i) == kHeaderBlockName;
            i = end;
            continue;
        }
        ++i;
    }
    return std::string::npos;
}

PluginHeaderReadResult ReadPluginHeader(const std::wstring& folder) {
    return ReadPluginHeader(folder, L"");
}

namespace {

// definitionFileは選ばれた定義ファイル(無ければ空)。
PluginHeaderStamp StampWithDefinition(const std::wstring& folder, const std::wstring& definitionFile,
                                      const std::string& iconTexture) {
    PluginHeaderStamp stamp;
    if (!definitionFile.empty()) {
        stamp.definitionPathUtf8 = rs::platform_text::WideToUtf8(definitionFile);
        ReadFileStamp(definitionFile, stamp.definitionWriteTime, stamp.definitionSize);
        if (!iconTexture.empty()) stamp.iconFound = FileExists(ResolvePath(DirOf(definitionFile), iconTexture));
    }
    const std::filesystem::path sidecar =
        std::filesystem::path(folder) / rs::platform_text::Utf8ToWide(rs::legacy_pi::sidecar::kStationSidecarFileName);
    if (!ReadFileStamp(sidecar, stamp.sidecarWriteTime, stamp.sidecarSize)) {
        stamp.sidecarWriteTime = -1;
        stamp.sidecarSize = 0;
    }
    ReadFileStamp(std::filesystem::path(folder) / rs::legacy_pi::sidecar::kTrainSidecarFileName,
                  stamp.trainSidecarWriteTime, stamp.trainSidecarSize);
    return stamp;
}

} // namespace

PluginHeaderStamp ReadPluginHeaderStamp(const std::wstring& folder, const std::string& iconTexture) {
    const std::vector<std::wstring> definitionFiles = FindDefinitionFiles(folder);
    return StampWithDefinition(folder, definitionFiles.empty() ? std::wstring() : definitionFiles.front(),
                               iconTexture);
}

PluginHeaderStamp ReadPluginHeaderStamp(const std::wstring& folder, const PluginHeaderReadResult& read) {
    PluginHeaderStamp stamp = StampWithDefinition(folder, rs::platform_text::Utf8ToWide(read.definitionPathUtf8),
                                                  read.header.iconTexture);
    for (const std::string& base : read.facts.pairedTextureBases) {
        for (const wchar_t* suffix : kPairedTextureSuffixes) {
            const std::string paired = FindPairedTexture(rs::platform_text::Utf8ToWide(base), suffix);
            if (!paired.empty()) stamp.pairedTextures.push_back(paired);
        }
    }
    stamp.modelFolderStamps = ScanModelFolders(read.facts.modelFolders).stamps;
    return stamp;
}

PluginHeaderStamp ReadPluginCatalogStamp(const std::wstring& folder, const PluginHeaderReadResult& read) {
    PluginHeaderReadResult current = read;
    const std::vector<std::wstring> files = FindDefinitionFiles(folder);
    current.definitionPathUtf8 = files.empty() ? std::string() : rs::platform_text::WideToUtf8(files.front());
    return ReadPluginHeaderStamp(folder, current);
}

namespace {

PluginCatalogFacts CollectFacts(const rs::legacy_pi::PluginDefinition& def, const std::wstring& folder,
                                const std::wstring& baseDir) {
    using rs::legacy_pi::PluginType;
    PluginCatalogFacts facts;
    // 軌間を持つ情報ブロックだけを採る。列車の既定値を軌間として扱わない。
    constexpr PluginType kGaugeTypes[] = {PluginType::Rail, PluginType::Tie, PluginType::Girder};
    if (std::ranges::find(kGaugeTypes, def.header.type) != std::end(kGaugeTypes))
        facts.gaugeMm = static_cast<int>(std::lround(static_cast<double>(def.gauge) * 1000.0));
    struct TrackCountSource { PluginType type; int count; int PluginCatalogFacts::*target; };
    const TrackCountSource counts[] = {
        {PluginType::Girder, def.trackNum, &PluginCatalogFacts::spanningTracks},
        {PluginType::Pier, def.pier.trackNum, &PluginCatalogFacts::spanningTracks},
        {PluginType::Pole, def.pole.trackNum, &PluginCatalogFacts::supportedTracks}};
    for (const TrackCountSource& source : counts)
        if (source.type == def.header.type) facts.*source.target = source.count;
    facts.stoppable = std::ranges::any_of(def.platforms, &rs::legacy_pi::PlatformDef::stoppable);
    facts.cabin = def.trainInfo.hasFrontCabin || def.trainInfo.hasTailCabin;
    facts.sound = !def.soundEffects.empty() || !def.railSound.wheelSoundFile.empty();
    const auto texture = [&](const std::string& base, const std::string& normal, const std::string& pbr) {
        facts.pbr |= !normal.empty() || !pbr.empty();
        if (base.empty()) return;
        const std::wstring resolved = ResolvePath(baseDir, base);
        facts.pairedTextureBases.push_back(rs::platform_text::WideToUtf8(resolved));
        for (const wchar_t* suffix : kPairedTextureSuffixes)
            facts.pbr |= !FindPairedTexture(resolved, suffix).empty();
    };
    for (const rs::legacy_pi::ModelPart& part : def.parts) {
        facts.sound |= part.kind == "Axle" && part.wheelSound;
        part.ForEachChangeTexture([&](std::size_t, const rs::legacy_pi::ChangeTextureRef& change) {
            texture(change.base, change.normal, change.pbr);
        });
    }
    for (const rs::legacy_pi::RailProfile& profile : def.railProfiles)
        texture(profile.texFileName, profile.materialExtra.normalTexFileName, profile.materialExtra.pbrTexFileName);
    for (const rs::legacy_pi::StretchZyDef& stretch : def.stretchZys)
        texture(stretch.profile.texFileName, stretch.profile.materialExtra.normalTexFileName,
                stretch.profile.materialExtra.pbrTexFileName);
    for (const rs::legacy_pi::LineWiredmesh& wire : def.line.wiredmeshes)
        texture(wire.texFileName, wire.materialExtra.normalTexFileName, wire.materialExtra.pbrTexFileName);
    facts.modelFolders = CollectModelFolders(def, baseDir);
    facts.pbr |= ScanModelFolders(facts.modelFolders).pbr;
    struct SidecarSource { PluginType type; const char* file; };
    constexpr SidecarSource kSidecars[] = {
        {PluginType::Station, rs::legacy_pi::sidecar::kStationSidecarFileName},
        {PluginType::Train, rs::legacy_pi::sidecar::kTrainSidecarFileName}};
    for (const SidecarSource& source : kSidecars)
        if (source.type == def.header.type) facts.sidecar = FileExists(ResolvePath(folder, source.file));
    return facts;
}

} // namespace

PluginHeaderReadResult ReadPluginHeader(const std::wstring& folder, const std::wstring& definitionFileName) {
    PluginHeaderReadResult result;

    std::wstring definitionFile;
    if (definitionFileName.empty()) {
        const std::vector<std::wstring> definitionFiles = FindDefinitionFiles(folder);
        if (definitionFiles.empty()) {
            result.noDefinition = true;
            return result;
        }
        definitionFile = definitionFiles.front();
    } else {
        definitionFile = ResolvePath(folder, rs::platform_text::WideToUtf8(definitionFileName));
    }
    result.definitionPathUtf8 = rs::platform_text::WideToUtf8(definitionFile);

    bool readOk = false;
    std::string text = rs::platform_text::ReadFileAsUtf8(definitionFile, readOk);
    if (!readOk) return result;
    rs::legacy_pi::Diagnostics diagnostics;
    const rs::legacy_pi::PluginType type =
        rs::legacy_pi::Rs1PluginTypeFromPath(rs::platform_text::WideToUtf8(definitionFile));
    if (type != rs::legacy_pi::PluginType::Unknown)
        text = rs::legacy_pi::ConvertRs1Plugin(text, type, diagnostics);
    const rs::legacy_pi::PiDocument doc = rs::legacy_pi::Parse(text, diagnostics);
    for (const rs::legacy_pi::PiBlock& node : doc.nodes) {
        if (node.name != "PluginHeader") continue;
        result.header = rs::legacy_pi::BuildPluginHeader(node);
        result.ok = true;
        break;
    }
    if (!result.ok) return result;
    result.facts = CollectFacts(rs::legacy_pi::BuildPluginDefinition(doc), folder, DirOf(definitionFile));

    if (!result.header.iconTexture.empty()) {
        const std::wstring iconPath = ResolvePath(DirOf(definitionFile), result.header.iconTexture);
        if (FileExists(iconPath)) result.iconPathUtf8 = rs::platform_text::WideToUtf8(iconPath);
    }

    if (result.header.type == rs::legacy_pi::PluginType::Station) {
        result.hasSignal = rs::legacy_pi::sidecar::LoadStationSidecar(folder).hasSignal;
    }
    return result;
}

} // namespace rs::legacy_plugin
