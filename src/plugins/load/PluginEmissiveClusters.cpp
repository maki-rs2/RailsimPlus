// PluginEmissiveClusters.cpp - 自己発光の面のまとまりを作る(組立メッシュの LoadedPlugin::emissiveClusters と、
// 定義の結合メッシュの PluginRenderDefinition::emissiveClusters)
#include <algorithm>
#include <chrono>
#include <unordered_map>

#include <spdlog/spdlog.h>

#include "PluginLoader.h"
#include "PluginRenderDefinition.h"
#include "../../platform/text/Encoding.h"
#include "../../render/resource/RenderTuning.h"
#include "../../render/resource/TextureLoader.h"

namespace rs::legacy_plugin {

namespace {

bool AnyPositive(const float rgb[3]) { return rgb[0] > 0.0f || rgb[1] > 0.0f || rgb[2] > 0.0f; }

// 材質の範囲 [begin, end) のうち、実行時に発光しうるものに印を付ける。読込時の Emissive が0でない材質と、
// part の ChangeMaterial で Emissive を0でない値にする指定の対象。part が nullptr なら前者だけ見る。
void MarkEmissiveCandidates(const std::vector<rs::render::Material>& materials, std::size_t begin, std::size_t end,
                            const rs::legacy_pi::ModelPart* part, std::vector<bool>& candidates) {
    end = std::min(end, std::min(materials.size(), candidates.size()));
    for (std::size_t m = begin; m < end; ++m)
        if (AnyPositive(materials[m].emissive)) candidates[m] = true;
    if (part == nullptr) return;
    for (const rs::legacy_pi::ChangeMaterialCustomizer& change : part->changeMaterials) {
        if (!change.hasEmissive || !AnyPositive(change.emissive)) continue;
        for (const int id : change.materialIds) {
            const std::size_t index = begin + static_cast<std::size_t>(id);
            if (id >= 0 && index < end) candidates[index] = true;
        }
    }
}

// 実行時に発光しうる材質(assemblyMesh の番号)。部品の定義に対応しない配置(StretchZY)の材質は、頂点を毎フレーム
// 書き換えることがあり、CPU 側の位置が描いている位置と合わないので対象にしない。
std::vector<bool> CollectCandidateMaterials(const LoadedPlugin& lp) {
    const rs::render::Mesh& mesh = lp.assemblyMesh;
    std::vector<bool> candidates(mesh.materials.size(), false);
    for (std::size_t p = 0; p < lp.assemblyPlacements.size(); ++p) {
        const LoadedPlugin::PartPlacement& placement = lp.assemblyPlacements[p];
        if (placement.partDefIndex < 0) continue;
        const std::size_t end = p + 1 < lp.assemblyPlacements.size() ? lp.assemblyPlacements[p + 1].matBase
                                                                      : mesh.materials.size();
        const std::size_t partIndex = static_cast<std::size_t>(placement.partDefIndex);
        MarkEmissiveCandidates(mesh.materials, placement.matBase, end,
                               partIndex < lp.def.parts.size() ? &lp.def.parts[partIndex] : nullptr, candidates);
    }
    // def.parts を持たない合成メッシュ(AdoptMeshAsAssembly の配置1件)は、partDefIndex が -1 でも頂点は動かない。
    if (lp.assemblyPlacements.size() == 1 && lp.def.parts.empty() && lp.stretchZyParts.empty())
        MarkEmissiveCandidates(mesh.materials, 0, mesh.materials.size(), nullptr, candidates);
    return candidates;
}

// 定義の結合メッシュで、実行時に発光しうる材質(結合メッシュの材質の番号)。全候補を対象にする。
std::vector<bool> CollectDefinitionCandidateMaterials(const PluginRenderDefinition& definition) {
    std::vector<bool> candidates(definition.mesh.materials.size(), false);
    for (const CandidateLayoutRow& row : definition.layout->rows) {
        if (!row.ok || row.partDefIndex < 0 || static_cast<std::size_t>(row.partDefIndex) >= definition.parts.size())
            continue;
        MarkEmissiveCandidates(definition.mesh.materials, row.materials.first, row.materials.first + row.materials.count,
                               &definition.parts[static_cast<std::size_t>(row.partDefIndex)], candidates);
    }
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
                                                 const std::string& label) {
    const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    EmissiveClusterSet::Clusters clusters = BuildMeshEmissiveClusters(mesh, candidates);
    const double elapsedMs =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    // 時間の多くは画像の読込。描画のテクスチャと LoadImageRGBA のキャッシュを分け合う。
    spdlog::debug("[local_light] 発光面のまとまり {}件({:.1f}ms): {}", clusters.size(), elapsedMs, label);
    return clusters;
}

// mesh の発光しうる面だけを写し、ワーカーでまとまりを作る受け皿を返す(積んだらすぐ戻る)。
// mesh は次の組み直しで書き換わりうるので、写しを渡す。
std::shared_ptr<EmissiveClusterSet> PostBackgroundClusters(const rs::render::Mesh& mesh,
                                                           const std::vector<bool>& candidates, std::string label) {
    const std::shared_ptr<const rs::render::Mesh> faces =
        std::make_shared<const rs::render::Mesh>(rs::render::ExtractEmissiveMesh(mesh, candidates));
    std::shared_ptr<EmissiveClusterSet> set = std::make_shared<EmissiveClusterSet>(
        [faces, candidates, label = std::move(label)] { return BuildLoggedClusters(*faces, candidates, label); });
    PostEmissiveClusterJob(set);
    return set;
}

bool AnyCandidate(const std::vector<bool>& candidates) {
    return std::any_of(candidates.begin(), candidates.end(), [](const bool candidate) { return candidate; });
}

} // namespace

void RefreshEmissiveClusters(LoadedPlugin& lp, EmissiveBuildTiming timing) {
    lp.emissiveClusters.reset();
    if (!lp.hasAssembly) return;
    const std::vector<bool> candidates = CollectCandidateMaterials(lp);
    if (!AnyCandidate(candidates)) return;

    const std::string label = rs::platform_text::WideToUtf8(lp.defPath);
    if (timing == EmissiveBuildTiming::Now) {
        EmissiveClusterSet::Clusters clusters = BuildLoggedClusters(lp.assemblyMesh, candidates, label);
        if (!clusters.empty()) lp.emissiveClusters = std::make_shared<EmissiveClusterSet>(std::move(clusters));
        return;
    }
    lp.emissiveClusters = PostBackgroundClusters(lp.assemblyMesh, candidates, label);
}

void StartDefinitionEmissiveClusters(PluginRenderDefinition& definition) {
    definition.emissiveClusters.reset();
    // StretchZY を含む定義は、組み立てから描くので使わない。
    if (definition.hasStretchZy || !definition.layout) return;
    const std::vector<bool> candidates = CollectDefinitionCandidateMaterials(definition);
    if (!AnyCandidate(candidates)) return;
    definition.emissiveClusters = PostBackgroundClusters(definition.mesh, candidates, definition.sourceKey);
}

} // namespace rs::legacy_plugin
