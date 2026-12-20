#include "PreloadTextureSet.h"

#include <algorithm>
#include <iterator>
#include <set>

#include <spdlog/spdlog.h>

#include "../../render/pipeline/MeshPipelineTypes.h"
#include "PluginSession.h"
#include "../../plugins/load/PluginRenderDefinition.h"

namespace rs::app {

namespace {

// 1つのシステムスイッチについて「実行時に取りうる値」を並べたもの。
struct HypothesisAxis {
    std::string name;
    std::vector<int32_t> values;
};

std::vector<HypothesisAxis> BuildAxes(const PluginSession& session) {
    std::vector<HypothesisAxis> axes;
    for (const char* name : rs::legacy_pi::SystemSwitchNamesWithSource(
             rs::legacy_pi::SystemSwitchSource::StationRuntime)) {
        if (session.SystemSwitches().find(name) == session.SystemSwitches().end()) continue;
        axes.push_back({name, {int32_t(0), int32_t(-1)}});
    }
    const char* camDistName = rs::legacy_pi::SystemSwitchName(rs::legacy_pi::SystemSwitchId::CamDist);
    if (session.SystemSwitches().find(camDistName) != session.SystemSwitches().end()) {
        // UpdateCamDistは生の距離をバンド開始値へ量子化して書くため、_CAMDISTが
        // 実行時に取りうる値の集合はバンド開始値そのもの(CollectCamDistBands)。
        // 量子化不可(条件式が解析できない)プラグインでは生の距離が入りうるので
        // 完全な集合ではないが、解析できた条件ぶんは拾えるので最善努力で使う。
        const std::vector<int32_t>& bands = session.CamDistBandStarts();
        if (!bands.empty()) axes.push_back({camDistName, bands});
    }
    return axes;
}


// axesの値をindicesで選んだ1組の仮定値の下で、activeになりうるテクスチャを集める。
void CollectForHypothesis(const PluginSession& session, const std::vector<HypothesisAxis>& axes,
                          const std::vector<size_t>& indices,
                          const std::vector<SessionMaterialPlacement>* rowPlacements, bool includeAnimations,
                          PreloadTextureSet& out) {
    const rs::legacy_pi::SwitchResolver resolver = [&](const std::string& name) -> int32_t {
        for (size_t axis = 0; axis < axes.size(); ++axis) {
            if (axes[axis].name != name) continue;
            return axes[axis].values[indices[axis]];
        }
        return session.ResolveSwitch(name);
    };
    const rs::legacy_pi::ActiveTriggers active = rs::legacy_pi::Evaluate(*session.plugin.def.switchProgram, resolver);
    if (includeAnimations)
        for (const rs::legacy_plugin::PartAnimationRuntime& art : session.animationRuntimes)
            art.CollectTimedTexturesForResolver(active, out.animationTextures);
    if (rowPlacements == nullptr) {
        for (const rs::legacy_plugin::PartMaterialRuntime& mrt : session.materialRuntimes)
            mrt.CollectTextureCandidatesForResolver(active, out.materialTextures);
        return;
    }
    for (const SessionMaterialPlacement& placement : *rowPlacements)
        if (placement.material != nullptr) placement.material->CollectTextureCandidatesForResolver(active, out.materialTextures);
}

template <typename T>
void SortUnique(std::vector<T>& values) {
    std::sort(values.begin(), values.end());
    values.erase(std::unique(values.begin(), values.end()), values.end());
}

// axesの仮定値(直積、上限超過なら1次元ずつの縮退)でテクスチャ集合を求める。
PreloadTextureSet CollectForAxes(const PluginSession& session, const std::vector<HypothesisAxis>& axes,
                                 const std::vector<SessionMaterialPlacement>* rowPlacements, bool includeAnimations) {
    PreloadTextureSet result;

    size_t productCount = 1;
    for (const HypothesisAxis& axis : axes) {
        // 上限を超えた時点で打ち切る(桁溢れ回避も兼ねる)。
        if (axis.values.size() > kMaxPreloadHypotheses / productCount) {
            productCount = kMaxPreloadHypotheses + 1;
            break;
        }
        productCount *= axis.values.size();
    }

    std::vector<size_t> indices(axes.size(), 0);
    if (productCount <= kMaxPreloadHypotheses) {
        // 直積を総当り。スイッチ同士を組み合わせた条件
        // (`If "_CAMDIST" < n & "_APPROACH1"` 等)も漏らさない。
        for (size_t combo = 0; combo < productCount; ++combo) {
            size_t rest = combo;
            for (size_t axis = 0; axis < axes.size(); ++axis) {
                indices[axis] = rest % axes[axis].values.size();
                rest /= axes[axis].values.size();
            }
            CollectForHypothesis(session, axes, indices, rowPlacements, includeAnimations, result);
        }
        result.hypothesisCount = productCount;
    } else {
        // 縮退モード: 1次元ずつ動かし、他は先頭の値に固定する。組合せ条件の
        // 一部を取りこぼしうるが、読込時間が組合せ爆発するよりは軽い取りこぼしを選ぶ。
        result.degraded = true;
        CollectForHypothesis(session, axes, indices, rowPlacements, includeAnimations, result);
        result.hypothesisCount = 1;
        for (size_t axis = 0; axis < axes.size(); ++axis) {
            for (size_t value = 1; value < axes[axis].values.size(); ++value) {
                indices[axis] = value;
                CollectForHypothesis(session, axes, indices, rowPlacements, includeAnimations, result);
                ++result.hypothesisCount;
            }
            indices[axis] = 0;
        }
    }

    result.animationTextures.erase(std::remove(result.animationTextures.begin(),
                                               result.animationTextures.end(), std::string()),
                                   result.animationTextures.end());
    SortUnique(result.animationTextures);
    SortUnique(result.materialTextures);
    return result;
}



} // namespace

PreloadTextureSet CollectPreloadTextures(const PluginSession& session,
                                         const std::vector<SessionMaterialPlacement>* rowPlacements,
                                         bool includeAnimations) {
    return CollectForAxes(session, BuildAxes(session), rowPlacements, includeAnimations);
}

PreloadTextureSet CollectPreloadTextures(const rs::legacy_plugin::PluginRenderDefinition& definition) {
    PreloadTextureSet result;
    const rs::legacy_pi::ActiveTriggers unused;
    for (const rs::render::Material& material : definition.mesh.materials)
        if (!material.texturePath.empty()) result.materialTextures.push_back({material.texturePath, material.normalPath, material.ormPath});
    for (const rs::legacy_plugin::PartMaterialRuntime& material : definition.materials)
        material.CollectTextureCandidatesForResolver(unused, result.materialTextures, true);
    for (const rs::legacy_plugin::PartAnimationRuntime& animation : definition.animations)
        animation.CollectTimedTexturesForResolver(unused, result.animationTextures, true);
    SortUnique(result.materialTextures);
    SortUnique(result.animationTextures);
    return result;
}

size_t PreloadEntryCount(const PreloadTextureSet& set) {
    return set.animationTextures.size() + set.materialTextures.size();
}

std::array<std::string, 3> PreloadEntryPaths(const PreloadTextureSet& set, size_t index) {
    // アニメ分は実行時の適用経路もnormal/pbrを渡さないので、baseだけの3つ組で登録する。
    const size_t animationCount = set.animationTextures.size();
    if (index < animationCount) return {set.animationTextures[index], "", ""};
    return set.materialTextures[index - animationCount];
}

void PreloadTextureEntries(rs::render::MeshPipeline& pipeline, ID3D12Device* device,
                           DirectX::ResourceUploadBatch& upload, const PreloadTextureSet& set,
                           size_t begin, size_t end, bool warnOnFailure) {
    end = std::min(end, PreloadEntryCount(set));
    for (size_t i = begin; i < end; ++i) {
        // ChangeTexture分は仮定値ごとに同じ3つ組が重複しうるが、プールは3つ組キーなので
        // 重複しても再登録されない。
        const auto [base, normal, pbr] = PreloadEntryPaths(set, i);
        if (base.empty()) continue;
        rs::render::PreloadedTexInfo info;
        if (!pipeline.PreloadTexture(device, upload, base, normal, pbr, info) && warnOnFailure)
            spdlog::warn("[preload_texture] 事前ロードに失敗しました(スロットの上限か読込エラー): {}", base);
    }
}

PreloadTextureSet PreloadSessionTextures(rs::render::MeshPipeline& pipeline, ID3D12Device* device,
                                         DirectX::ResourceUploadBatch& upload, const PluginSession& session,
                                         const std::vector<SessionMaterialPlacement>* rowPlacements,
                                         bool includeAnimations) {
    PreloadTextureSet set = CollectPreloadTextures(session, rowPlacements, includeAnimations);
    PreloadTextureEntries(pipeline, device, upload, set, 0, PreloadEntryCount(set), /*warnOnFailure=*/false);
    return set;
}

} // namespace rs::app
