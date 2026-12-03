#include "ModelFolderPbrScan.h"

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <iterator>
#include <map>
#include <set>
#include <string_view>

#include "../../platform/text/Encoding.h"
#include "../schema/PluginSchema.h"
#include "PluginPaths.h"

namespace rs::legacy_plugin {

namespace {

namespace fs = std::filesystem;

std::wstring ToLower(std::wstring text) {
    for (wchar_t& ch : text) ch = static_cast<wchar_t>(std::towlower(ch));
    return text;
}

// 1つのフォルダの一覧から得る値。
struct FolderListing {
    bool pair = false;
    std::vector<fs::path> subFolders;
    std::int64_t writeTime = 0;
};

bool EndsWith(const std::wstring& text, std::wstring_view tail) {
    return text.size() > tail.size() && std::wstring_view(text).substr(text.size() - tail.size()) == tail;
}

// 小文字にしたファイル名の集合に、組(名前と名前+接尾辞)があるか。FindPairedTextureと同じく、
// 接尾辞は最後の「.」の手前に付ける。
bool HasPair(const std::set<std::wstring>& names) {
    for (const std::wstring& name : names) {
        const std::size_t dot = name.find_last_of(L'.');
        if (dot == std::wstring::npos) continue;
        const std::wstring_view extension = std::wstring_view(name).substr(dot);
        if (std::ranges::find(kTextureExtensions, extension) == std::end(kTextureExtensions)) continue;
        const std::wstring stem = name.substr(0, dot);
        for (const wchar_t* suffix : kPairedTextureSuffixes) {
            const std::wstring lowered = ToLower(suffix);
            if (!EndsWith(stem, lowered)) continue;
            if (names.contains(stem.substr(0, stem.size() - lowered.size()) + name.substr(dot))) return true;
        }
    }
    return false;
}

FolderListing List(const fs::path& folder) {
    FolderListing listing;
    std::error_code ec;
    const fs::file_time_type time = fs::last_write_time(folder, ec);
    listing.writeTime = ec ? -1 : static_cast<std::int64_t>(time.time_since_epoch().count());
    std::set<std::wstring> names;
    for (fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        std::error_code entryError;
        if (it->is_directory(entryError)) listing.subFolders.push_back(it->path());
        else names.insert(ToLower(it->path().filename().wstring()));
    }
    listing.pair = HasPair(names);
    std::ranges::sort(listing.subFolders);
    return listing;
}

} // namespace

std::vector<std::string> CollectModelFolders(const rs::legacy_pi::PluginDefinition& def, const std::wstring& baseDir) {
    std::vector<std::string> folders;
    std::set<std::wstring> seen;
    const auto add = [&](const std::string& file) {
        if (file.empty()) return;
        const std::wstring folder = DirOf(ResolvePath(baseDir, file));
        if (folder.empty() || !seen.insert(ToLower(folder)).second) return;
        folders.push_back(rs::platform_text::WideToUtf8(folder));
    };
    for (const rs::legacy_pi::ModelPart& part : def.parts) {
        add(part.modelFile);
        add(part.baseModelFile);
        for (const rs::legacy_pi::ChangeModelRef& change : part.changeModels) add(change.modelFile);
    }
    for (const rs::legacy_pi::PierPartRef* pierPart : {&def.pier.joint, &def.pier.head, &def.pier.base}) {
        add(pierPart->modelFile);
    }
    return folders;
}

ModelFolderScan ScanModelFolders(const std::vector<std::string>& foldersUtf8) {
    ModelFolderScan scan;
    std::map<std::wstring, FolderListing> listed;
    const auto list = [&](const fs::path& folder) -> const FolderListing& {
        const auto [it, inserted] = listed.try_emplace(ToLower(folder.wstring()));
        if (inserted) it->second = List(folder);
        return it->second;
    };
    std::set<std::wstring> stamped;
    const auto stamp = [&](const fs::path& folder, const FolderListing& listing) {
        if (!stamped.insert(ToLower(folder.wstring())).second) return;
        scan.stamps.push_back(rs::platform_text::WideToUtf8(folder.wstring()) + '\t' +
                              std::to_string(listing.writeTime));
    };
    for (const std::string& utf8 : foldersUtf8) {
        const fs::path folder = rs::platform_text::Utf8ToWide(utf8);
        const FolderListing& top = list(folder);
        stamp(folder, top);
        scan.pbr |= top.pair;
        for (const fs::path& sub : top.subFolders) {
            const FolderListing& child = list(sub);
            stamp(sub, child);
            scan.pbr |= child.pair;
        }
    }
    return scan;
}

} // namespace rs::legacy_plugin
