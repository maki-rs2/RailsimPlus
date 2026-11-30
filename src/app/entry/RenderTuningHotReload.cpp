#include "RenderTuningHotReload.h"

#include <spdlog/spdlog.h>

#include <utility>
#include <variant>

#include "../../platform/file/AssetPath.h"
#include "../../platform/file/FileRead.h"
#include "../../platform/text/Encoding.h"

namespace rs::app {

namespace {

// 確認の間隔[秒]。
constexpr double kCheckIntervalSeconds = 0.5;
constexpr const char* kRenderTuningAssetPath = "assets/config/render_tuning.json";

using RenderTuning = rs::render::RenderTuning;
using TuningMember = std::variant<std::uint64_t RenderTuning::*, float RenderTuning::*, int RenderTuning::*>;
struct RestartField {
    const char* key;
    TuningMember member;
};

// 表にない項目は保存で反映される。一部だけ即時反映される項目も、固定された用途が残るため含める。
constexpr RestartField kRestartFields[] = {
    // キャッシュ予算と、アップロード時に求めるテクスチャのアルファ統計・メッシュの分類。
    {"modelCacheBudgetBytes", &RenderTuning::modelCacheBudgetBytes},
    {"textureCacheBudgetBytes", &RenderTuning::textureCacheBudgetBytes},
    {"semiAlphaLow", &RenderTuning::semiAlphaLow},
    {"semiAlphaHigh", &RenderTuning::semiAlphaHigh},
    {"semiAlphaMinFraction", &RenderTuning::semiAlphaMinFraction},
    // メッシュ・粒子・大気のシェーダをコンパイルするときの定数。
    {"cutoutOccluderAlphaThreshold", &RenderTuning::cutoutOccluderAlphaThreshold},
    {"ambientIntensity", &RenderTuning::ambientIntensity},
    {"nightAmbientIntensity", &RenderTuning::nightAmbientIntensity},
    {"nightAmbientFloor", &RenderTuning::nightAmbientFloor},
    {"specularAaStrength", &RenderTuning::specularAaStrength},
    {"defaultRoughness", &RenderTuning::defaultRoughness},
    {"defaultMetallic", &RenderTuning::defaultMetallic},
    {"specularF0Scale", &RenderTuning::specularF0Scale},
    {"powerRoughnessScale", &RenderTuning::powerRoughnessScale},
    {"envSpecMetallic", &RenderTuning::envSpecMetallic},
    {"envSpecRoughness", &RenderTuning::envSpecRoughness},
    {"atmosphereAerosolOpticalDepth", &RenderTuning::atmosphereAerosolOpticalDepth},
    {"sunDiskAngularDiameterDeg", &RenderTuning::sunDiskAngularDiameterDeg},
    {"skyRadianceScale", &RenderTuning::skyRadianceScale},
    {"sunLightScale", &RenderTuning::sunLightScale},
    // 大気遠近の資源とシェーダ、影のPSO。
    {"aerialPerspectiveSliceCount", &RenderTuning::aerialPerspectiveSliceCount},
    {"aerialPerspectiveTileSize", &RenderTuning::aerialPerspectiveTileSize},
    {"aerialPerspectiveMaxDistanceKm", &RenderTuning::aerialPerspectiveMaxDistanceKm},
    {"shadowDepthBias", &RenderTuning::shadowDepthBias},
    {"shadowSlopeScaledDepthBias", &RenderTuning::shadowSlopeScaledDepthBias},
    {"shadowCullMode", &RenderTuning::shadowCullMode},
    // 遠景の画像統計と、ビューアーの背景の消去色。
    {"landscapeContrast", &RenderTuning::landscapeContrast},
    {"tonemapExposure", &RenderTuning::tonemapExposure},
};

std::optional<rs::render::RenderTuning> ParseOrWarn(const std::string& text) {
    std::optional<rs::render::RenderTuning> parsed = rs::render::RenderTuning::TryParseJson(text);
    if (!parsed) spdlog::warn("[tuning] render_tuning.json を読めなかったため、前の値のまま続けます");
    return parsed;
}

}  // namespace

void WarnRenderTuningRestartChanges(const RenderTuning& previous, const RenderTuning& next) {
    for (const RestartField& field : kRestartFields) {
        const bool changed = std::visit([&previous, &next](const auto member) {
            return previous.*member != next.*member;
        }, field.member);
        if (changed) spdlog::warn("[tuning] 変更の反映には再起動が必要です: key={}", field.key);
    }
}

std::optional<rs::render::RenderTuning> PollRenderTuningReload(rs::platform_file::StableFileWatcher& watcher,
                                                               double nowSeconds) {
    const std::optional<std::string> text = watcher.Poll(nowSeconds);
    if (!text) return std::nullopt;
    return ParseOrWarn(*text);
}

std::optional<rs::render::RenderTuning> ReadRenderTuningFile(const std::filesystem::path& path) {
    const std::optional<std::string> text = rs::platform_file::ReadFileText(path);
    if (!text) return std::nullopt;
    return ParseOrWarn(*text);
}

void LoadRenderTuningFromSource() {
    std::optional<rs::render::RenderTuning> loaded =
        ReadRenderTuningFile(rs::platform_text::Utf8ToWide(rs::platform_file::ResolveAssetPath(kRenderTuningAssetPath)));
    if (!loaded) return;
    rs::render::RenderTuning::PublishReloaded(std::move(*loaded));
    spdlog::info("[tuning] 起動時に render_tuning.json を読みました");
}

void TickRenderTuningHotReload(std::optional<rs::platform_file::StableFileWatcher>& watcher, double nowSeconds) {
    if (!watcher) {
        // ソースツリー上のJSONを見る(見つからなければ空パスになり、ファイルが無い扱いで何も起きない)。
        watcher.emplace(rs::platform_text::Utf8ToWide(rs::platform_file::ResolveAssetPath(kRenderTuningAssetPath)),
                        kCheckIntervalSeconds);
    }
    std::optional<rs::render::RenderTuning> reloaded = PollRenderTuningReload(*watcher, nowSeconds);
    if (!reloaded) return;
    WarnRenderTuningRestartChanges(rs::render::RenderTuning::Embedded(), *reloaded);
    rs::render::RenderTuning::PublishReloaded(std::move(*reloaded));
    spdlog::info("[tuning] render_tuning.json を読み直しました");
}

}  // namespace rs::app
