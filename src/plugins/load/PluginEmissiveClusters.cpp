// PluginEmissiveClusters.cpp - 組立メッシュの自己発光の面のまとまり(LoadedPlugin::emissiveClusters)を作る
#include <chrono>
#include <unordered_map>

#include <spdlog/spdlog.h>

#include "PluginLoader.h"
#include "../../platform/text/Encoding.h"
#include "../../render/resource/RenderTuning.h"
#include "../../render/resource/TextureLoader.h"

namespace rs::legacy_plugin {

namespace {

bool AnyPositive(const float rgb[3]) { return rgb[0] > 0.0f || rgb[1] > 0.0f || rgb[2] > 0.0f; }

// 実行時に発光しうる材質(assemblyMesh の番号)。読込時の Emissive が0でない材質と、ChangeMaterial で
// Emissive を0でない値にする指定の対象。部品の定義に対応しない配置(StretchZY)の材質は、頂点を毎フレーム
// 書き換えることがあり、CPU 側の位置が描いている位置と合わないので対象にしない。
std::vector<bool> CollectCandidateMaterials(const LoadedPlugin& lp) {
    const rs::render::Mesh& mesh = lp.assemblyMesh;
    std::vector<bool> candidates(mesh.materials.size(), false);
    for (std::size_t i = 0; i < mesh.materials.size(); ++i) candidates[i] = AnyPositive(mesh.materials[i].emissive);
    std::vector<bool> fromPlacement(mesh.materials.size(), false);
    for (std::size_t p = 0; p < lp.assemblyPlacements.size(); ++p) {
        const LoadedPlugin::PartPlacement& placement = lp.assemblyPlacements[p];
        const std::size_t end = p + 1 < lp.assemblyPlacements.size() ? lp.assemblyPlacements[p + 1].matBase
                                                                      : mesh.materials.size();
        const bool partOfDef = placement.partDefIndex >= 0;
        for (std::size_t m = placement.matBase; m < end && m < candidates.size(); ++m) fromPlacement[m] = partOfDef;
        if (!partOfDef || static_cast<std::size_t>(placement.partDefIndex) >= lp.def.parts.size()) continue;
        for (const rs::legacy_pi::ChangeMaterialCustomizer& change :
             lp.def.parts[static_cast<std::size_t>(placement.partDefIndex)].changeMaterials) {
            if (!change.hasEmissive || !AnyPositive(change.emissive)) continue;
            for (const int id : change.materialIds) {
                const std::size_t index = placement.matBase + static_cast<std::size_t>(id);
                if (id >= 0 && index < end && index < candidates.size()) candidates[index] = true;
            }
        }
    }
    // def.parts を持たない合成メッシュ(AdoptMeshAsAssembly の配置1件)は、partDefIndex が -1 でも頂点は動かない。
    const bool adopted = lp.assemblyPlacements.size() == 1 && lp.def.parts.empty() && lp.stretchZyParts.empty();
    for (std::size_t i = 0; i < candidates.size(); ++i) candidates[i] = candidates[i] && (fromPlacement[i] || adopted);
    return candidates;
}

} // namespace

std::vector<rs::render::EmissiveCluster> BuildMeshEmissiveClusters(const rs::render::Mesh& mesh,
                                                                   const std::vector<bool>& candidates) {
    const rs::render::RenderTuning& tuning = rs::render::RenderTuning::Embedded();
    rs::render::EmissiveClusterTuning clusterTuning;
    clusterTuning.maxClusterSize = tuning.localLightEmissiveClusterSize;
    clusterTuning.weightExponent = tuning.localLightEmissiveWeightExponent;
    clusterTuning.litThreshold = tuning.localLightEmissiveLitThreshold;
    // 読んだ画像は、まとまりを作り終えるまでここで持つ(見る側は画素への参照だけを受け取る)。
    std::unordered_map<std::string, rs::render::ImageData> images;
    const rs::render::EmissiveImageLookup lookup =
        [&images](const std::string& path) -> std::optional<rs::render::EmissiveImageView> {
        auto found = images.find(path);
        if (found == images.end()) found = images.emplace(path, rs::render::LoadImageRGBA(path)).first;
        const rs::render::ImageData& image = found->second;
        if (!image.ok || image.pixels.size() < static_cast<std::size_t>(image.width) * image.height * 4) return std::nullopt;
        return rs::render::EmissiveImageView{image.width, image.height, image.pixels.data()};
    };
    return rs::render::BuildEmissiveClusters(mesh, candidates, lookup, clusterTuning);
}

namespace {

EmissiveClusterSet::Clusters BuildLoggedClusters(const rs::render::Mesh& mesh, const std::vector<bool>& candidates,
                                         const std::wstring& defPath) {
    const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    EmissiveClusterSet::Clusters clusters = BuildMeshEmissiveClusters(mesh, candidates);
    const double elapsedMs =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    // 時間の多くは画像の読込。描画のテクスチャと LoadImageRGBA のキャッシュを分け合う。
    spdlog::debug("[local_light] 発光面のまとまり {}件({:.1f}ms): {}", clusters.size(), elapsedMs,
                  rs::platform_text::WideToUtf8(defPath));
    return clusters;
}

} // namespace

void RefreshEmissiveClusters(LoadedPlugin& lp, EmissiveBuildTiming timing) {
    lp.emissiveClusters.reset();
    if (!lp.hasAssembly) return;
    const std::vector<bool> candidates = CollectCandidateMaterials(lp);
    bool any = false;
    for (const bool candidate : candidates) any = any || candidate;
    if (!any) return;

    if (timing == EmissiveBuildTiming::Now) {
        EmissiveClusterSet::Clusters clusters = BuildLoggedClusters(lp.assemblyMesh, candidates, lp.defPath);
        if (!clusters.empty()) lp.emissiveClusters = std::make_shared<EmissiveClusterSet>(std::move(clusters));
        return;
    }
    // 組立メッシュは次の組み直しで書き換わるので、要る面だけを写して渡す。
    const std::shared_ptr<const rs::render::Mesh> faces = std::make_shared<const rs::render::Mesh>(
        rs::render::ExtractEmissiveMesh(lp.assemblyMesh, candidates));
    lp.emissiveClusters = std::make_shared<EmissiveClusterSet>(
        [faces, candidates, defPath = lp.defPath] { return BuildLoggedClusters(*faces, candidates, defPath); });
    PostEmissiveClusterJob(lp.emissiveClusters);
}

} // namespace rs::legacy_plugin
