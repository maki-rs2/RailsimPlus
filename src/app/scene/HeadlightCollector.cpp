#include "HeadlightCollector.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>

#include "../plugin_session/FlareTextureUpload.h"
#include "../plugin_session/LensFlareStyleConvert.h"
#include "../../world/scene/ScenePlacement.h"
#include "../plugin_session/PluginSession.h"
#include "../../plugins/load/ModelMeshHelpers.h"
#include "../../render/resource/RenderTuning.h"
#include "../plugin_session/SessionFrameStep.h"
#include "EmissiveSourceResolve.h"
#include "SlotBatchRow.h"


namespace rs::app {

namespace {

// 持ち主の種類(編成・情景のスロットか、静的バッチの個体か)を分けるための値。
constexpr std::uint64_t kSlotOwnerTag = 0x51u;
constexpr std::uint64_t kStaticOwnerTag = 0x5Au;

// 64ビットの値を混ぜる(splitmix64 の仕上げ)。キーの衝突を減らすためだけに使う。
std::uint64_t MixKey(std::uint64_t value) {
    value ^= value >> 30;
    value *= 0xBF58476D1CE4E5B9ull;
    value ^= value >> 27;
    value *= 0x94D049BB133111EBull;
    value ^= value >> 31;
    return value;
}

std::uint64_t CombineKey(std::uint64_t seed, std::uint64_t value) { return MixKey(seed ^ (value + 0x9E3779B97F4A7C15ull)); }

std::uint64_t GuidKey(const rs::world::Guid& id) {
    std::uint64_t key = kStaticOwnerTag;
    for (std::uint8_t byte : id) key = CombineKey(key, byte);
    return key;
}

// 自己発光の面の光のキーは、灯具の添字と重ならないよう、この値から数える。
constexpr std::uint64_t kEmissiveKeyBase = 0x100000000ull;

// 光源の元の位置が、カメラから送る距離の内側か。まとまりを先に選り分けるときと、光にするときで同じ判定を使う。
bool WithinEmissiveCull(const rs::core::Vec3& position, const StaticHeadlightSource& view, float cullSq) {
    if (!view.hasView) return true;
    const rs::core::Vec3 toEye = position - rs::core::Vec3(view.eye[0], view.eye[1], view.eye[2]);
    return rs::core::Vec3::Dot(toEye, toEye) <= cullSq;
}

// まとまりごとに、中心がカメラから送る距離の内側かを nearFlags へ書く。どれかが内側なら真。
// 遠いスロットで材質の評価を省き、遠いまとまりを光源の元へ変換しないために先に見る。
bool MarkNearClusters(const std::vector<rs::render::EmissiveCluster>& clusters,
                      const std::vector<rs::core::Mat4>& partWorlds, const StaticHeadlightSource& view,
                      float cullDistance, std::vector<std::uint8_t>& nearFlags) {
    nearFlags.assign(clusters.size(), 0);
    const float cullSq = cullDistance * cullDistance;
    bool any = false;
    for (std::size_t i = 0; i < clusters.size(); ++i) {
        const rs::render::EmissiveCluster& cluster = clusters[i];
        if (cluster.partIndex >= partWorlds.size()) continue;
        const float point[4] = {cluster.center[0], cluster.center[1], cluster.center[2], 1.0f};
        float p[4];
        rs::core::TransformPoint4(partWorlds[cluster.partIndex], point, p);
        if (!WithinEmissiveCull(rs::core::Vec3(p[0], p[1], p[2]), view, cullSq)) continue;
        nearFlags[i] = 1;
        any = true;
    }
    return any;
}

// スロットの部品の行列(ワールド座標)。定義の行から描く組(byDefinition)はパーツ定義の添字の並び、
// そうでない組は組立の配置の並び(編成は車両の部品行列、情景は最後の姿勢を並べ直して配置の行列を掛けたもの)。
// 情景で姿勢がまだ無ければ偽。
bool GatherSlotPartWorlds(const SceneSlotPool::Slot& slot, bool byDefinition, std::vector<rs::core::Mat4>& partWorlds) {
    const PluginSession& session = slot.session;
    if (slot.isTrainCar) {
        if (byDefinition) {
            partWorlds = slot.carSnapshot.carDefPartWorlds;
            return true;
        }
        partWorlds.resize(slot.carSnapshot.carPartWorlds.size());
        for (std::size_t i = 0; i < partWorlds.size(); ++i)
            std::memcpy(partWorlds[i].m, slot.carSnapshot.carPartWorlds[i].world, sizeof(partWorlds[i].m));
        return true;
    }
    if (!slot.sceneryPick.hasLatestPose) return false;
    if (byDefinition) {
        partWorlds.resize(session.plugin.def.parts.size());
        for (std::size_t i = 0; i < partWorlds.size(); ++i)
            partWorlds[i] = DefinitionPartWorld(i, slot.sceneryPick.latestDynamicWorlds, slot.cachedEntityWorld);
        return true;
    }
    partWorlds = rs::legacy_plugin::GatherAssemblyPartWorlds(session.plugin, slot.sceneryPick.latestDynamicWorlds);
    for (rs::core::Mat4& world : partWorlds) world = rs::core::Mat4::Mul(world, slot.cachedEntityWorld);
    return true;
}

// スロットの自己発光の面の光源の元(ワールド座標)。row が nullptr でなければ定義の行から描く組で、clusters は
// 定義の全候補のまとまり。nullptr なら clusters は組立メッシュのまとまり。姿勢がまだ無いか、
// どのまとまりもカメラから遠ければ偽。カメラから遠いまとまりは出さない。
bool CollectSlotEmissiveSources(const SceneSlotPool::Slot& slot, const rs::legacy_plugin::PluginRenderRow* row,
                                const std::vector<rs::render::EmissiveCluster>& clusters,
                                const StaticHeadlightSource& view, const rs::render::LocalLightTuning& tuning,
                                std::vector<rs::core::Mat4>& partWorlds, std::vector<std::uint8_t>& nearClusters,
                                std::vector<EmissiveSource>& out) {
    const PluginSession& session = slot.session;
    if (!GatherSlotPartWorlds(slot, row != nullptr, partWorlds)) return false;
    if (!MarkNearClusters(clusters, partWorlds, view, tuning.emissiveCullDistance, nearClusters)) return false;
    if (row != nullptr) {
        AppendRowEmissiveSources(*session.plugin.renderDefinition, *row, clusters, partWorlds, &nearClusters, out);
        return true;
    }
    const SessionMaterialState material{&session.plugin, &session.materialRuntimes, &session.ActiveSwitchTriggers(),
                                        session.SwitchGeneration(), session.DayAlpha()};
    AppendEmissiveSources(clusters, ResolveSessionEmissive(material),
                          [&](std::size_t clusterIndex, const rs::render::EmissiveCluster& cluster) -> const rs::core::Mat4* {
                              return nearClusters[clusterIndex] != 0 ? &partWorlds[cluster.partIndex] : nullptr;
                          },
                          out);
    return true;
}

// 光源の元(ワールド座標)を照らす光にする。カメラから遠いものと、同じ持ち主の灯具のすぐ近くのものは出さない。
void AppendEmissiveLights(const std::vector<EmissiveSource>& sources,
                          const std::vector<rs::core::Vec3>& headlightPositions, std::uint64_t ownerKey,
                          const StaticHeadlightSource& view, const rs::render::LocalLightTuning& tuning,
                          std::vector<rs::render::LocalLight>& out) {
    const float cullSq = tuning.emissiveCullDistance * tuning.emissiveCullDistance;
    for (const EmissiveSource& source : sources) {
        if (!WithinEmissiveCull(source.position, view, cullSq)) continue;
        AppendEmissiveLight(source, headlightPositions, CombineKey(ownerKey, kEmissiveKeyBase + source.clusterIndex),
                            tuning, out);
    }
}

} // namespace

void HeadlightCollector::AppendSession(const PluginSession& session, std::uint64_t ownerKey,
                                       FlareTextureSlots& textureSlots,
                                       std::vector<rs::render::HeadlightLight>& out) {
    const rs::legacy_pi::ActiveTriggers& switchResolver = session.ActiveSwitchTriggers();
    const std::size_t count = std::min(session.headlightAttachments.size(), session.headlightStates.size());
    for (std::size_t i = 0; i < count; ++i) {
        const HeadlightAttachment& attachment = session.headlightAttachments[i];
        const HeadlightRuntimeState& state = session.headlightStates[i];
        // 位置をまだ求めていない灯具(Tickが走る前のスロット)は原点で光ってしまうので出さない。
        if (!state.hasWorld) continue;
        if (!switchResolver(attachment.trig)) continue;

        out.push_back(MakeLight(attachment, state.worldPos, state.worldDir, CombineKey(ownerKey, i), textureSlots));
    }
}

rs::render::HeadlightLight HeadlightCollector::MakeLight(const HeadlightAttachment& attachment,
                                                         const rs::core::Vec3& position,
                                                         const rs::core::Vec3& direction, std::uint64_t key,
                                                         FlareTextureSlots& textureSlots) {
    if (!attachment.resolvedStyle) {
        std::shared_ptr<const rs::render::FlareStyle>& style = styles_[attachment.styleKey];
        if (!style) {
            const TextureSlotAssigner assignSlot = [&textureSlots](const std::string& file) -> std::uint32_t {
                return file.empty() ? FlareTextureSlots::kUnassigned : textureSlots.Assign(file);
            };
            style = std::make_shared<const rs::render::FlareStyle>(ConvertLensFlare(attachment.flare, assignSlot));
        }
        attachment.resolvedStyle = style;
    }
    const std::shared_ptr<const rs::render::FlareStyle>& style = attachment.resolvedStyle;
    rs::render::HeadlightLight light;
    light.key = key;
    light.position = position;
    light.direction = direction;
    light.maxDistance = attachment.maxDistance;
    light.style = style;
    return light;
}

void HeadlightCollector::AppendTrack(const TrackLightList& list, const StaticHeadlightSource& view,
                                     const rs::render::LocalLightTuning& tuning, FlareTextureSlots& textureSlots,
                                     CollectedLights& out) {
    for (std::size_t i = 0; i < list.lamps.size(); ++i) {
        const TrackLamp& lamp = list.lamps[i];
        out.headlights.push_back(
            MakeLight(lamp.attachment, lamp.position, lamp.direction, CombineKey(list.keyBase, i), textureSlots));
    }
    if (!tuning.emissiveEnabled) return;
    const rs::core::Vec3 eye(view.eye[0], view.eye[1], view.eye[2]);
    const float cullSq = tuning.emissiveCullDistance * tuning.emissiveCullDistance;
    for (const rs::render::LocalLight& light : list.emissive) {
        const rs::core::Vec3 toEye = light.position - eye;
        if (view.hasView && rs::core::Vec3::Dot(toEye, toEye) > cullSq) continue;
        out.emissive.push_back(light);
    }
}

void HeadlightCollector::AppendStatic(const StaticHeadlightSource& source, const rs::render::LocalLightTuning& tuning,
                                      FlareTextureSlots& textureSlots, CollectedLights& out) {
    if (source.roster == nullptr || source.graph == nullptr || !source.findEntity) return;
    std::vector<rs::core::Vec3>& headlightPositions = scratch_.headlightPositions;
    std::vector<EmissiveSource>& emissiveWorld = scratch_.sources;
    for (const StaticHeadlightRoster::EntryMap::value_type& item : source.roster->Entries()) {
        const rs::world::SceneEntity* entity = source.findEntity(item.first, item.second.signalModel);
        if (entity == nullptr) continue;
        const rs::core::Mat4 entityWorld = rs::world::ResolveWorldMatrix(entity->placement, *source.graph);
        const float position[3] = {entityWorld.m[12], entityWorld.m[13], entityWorld.m[14]};
        const std::size_t variant =
            item.second.SelectIndex(source.sharedState, source.hasView, source.eye, source.fovYRadians, position);
        const std::uint64_t ownerKey = GuidKey(item.first);
        headlightPositions.clear();
        if (const std::vector<StaticHeadlight>* lights = item.second.HeadlightsAt(variant)) {
            for (std::size_t i = 0; i < lights->size(); ++i) {
                const StaticHeadlight& light = (*lights)[i];
                const HeadlightRuntimeState pose =
                    ComputeHeadlightWorldPose(light.attachment, light.partWorld, entityWorld);
                headlightPositions.push_back(pose.worldPos);
                out.headlights.push_back(
                    MakeLight(light.attachment, pose.worldPos, pose.worldDir, CombineKey(ownerKey, i), textureSlots));
            }
        }
        const EmissiveSourceSet* emissive = tuning.emissiveEnabled ? item.second.EmissiveAt(variant) : nullptr;
        if (emissive == nullptr) continue;
        // どの光源の元もカメラから遠い個体は、変換の前に飛ばす(配置の拡大は扱わない。個体の拡大は1とみなす)。
        if (source.hasView) {
            const rs::core::Vec3 toEye(position[0] - source.eye[0], position[1] - source.eye[1], position[2] - source.eye[2]);
            const float reach = tuning.emissiveCullDistance + emissive->radius;
            if (rs::core::Vec3::Dot(toEye, toEye) > reach * reach) continue;
        }
        // 焼き込んだ光源の元は個体の座標なので、配置の行列でワールドへ移す。
        emissiveWorld.clear();
        for (const EmissiveSource& local : emissive->sources)
            emissiveWorld.push_back(TransformEmissiveSource(local, entityWorld));
        AppendEmissiveLights(emissiveWorld, headlightPositions, ownerKey, source, tuning, out.emissive);
    }
}

CollectedLights HeadlightCollector::Collect(const std::vector<SceneSlotPool::Slot>& slots,
                                            const StaticHeadlightSource& staticSource, bool localLights,
                                            FlareTextureSlots& textureSlots, rs::render::LensFlarePass& pass) {
    rs::render::LocalLightTuning tuning = rs::render::LocalLightTuningFrom(rs::render::RenderTuning::Embedded());
    tuning.emissiveEnabled = tuning.emissiveEnabled && localLights;
    CollectedLights lights;
    std::vector<EmissiveSource>& sources = scratch_.sources;
    std::vector<rs::core::Vec3>& headlightPositions = scratch_.headlightPositions;
    for (std::size_t slotIndex = 0; slotIndex < slots.size(); ++slotIndex) {
        const SceneSlotPool::Slot& slot = slots[slotIndex];
        if (!slot.used) continue;
        // 編成車両はスナップショットが確立するまで原点のままなので、出さない(音源と同じ)。
        if (slot.isTrainCar && !slot.carSnapshot.carSnapshotValid) continue;
        const std::uint64_t ownerKey = CombineKey(kSlotOwnerTag, slotIndex);
        const std::size_t firstHeadlight = lights.headlights.size();
        AppendSession(slot.session, ownerKey, textureSlots, lights.headlights);
        if (!tuning.emissiveEnabled) continue;
        // 描くときと同じ判定(SlotNeedsAssembly)で選ぶ。定義の行から描く組は定義のまとまりと行の材質、
        // 組み立てから描く組は組立メッシュのまとまりと今の材質を使う。
        const rs::legacy_plugin::PluginRenderRow* definitionRow =
            EnsureSlotRow(slot);
        const bool byAssembly = SlotNeedsAssembly(slot, definitionRow);
        const rs::legacy_plugin::PluginRenderRow* row = byAssembly ? nullptr : definitionRow;
        const rs::legacy_plugin::EmissiveClusterSet* clusterSet = byAssembly
            ? slot.session.plugin.emissiveClusters.get() : slot.session.plugin.renderDefinition->emissiveClusters.get();
        if (clusterSet == nullptr) continue;
        // 作り終える前のモデルは、出来上がるフレームから光る。
        const std::vector<rs::render::EmissiveCluster>* clusters = clusterSet->Ready();
        if (clusters == nullptr || clusters->empty()) continue;
        sources.clear();
        if (!CollectSlotEmissiveSources(slot, row, *clusters, staticSource, tuning, scratch_.partWorlds,
                                        scratch_.nearClusters, sources)) continue;
        headlightPositions.clear();
        for (std::size_t i = firstHeadlight; i < lights.headlights.size(); ++i)
            headlightPositions.push_back(lights.headlights[i].position);
        AppendEmissiveLights(sources, headlightPositions, ownerKey, staticSource, tuning, lights.emissive);
    }
    AppendStatic(staticSource, tuning, textureSlots, lights);
    if (staticSource.trackLights != nullptr) {
        AppendTrack(staticSource.trackLights->extruded, staticSource, tuning, textureSlots, lights);
        AppendTrack(staticSource.trackLights->placements, staticSource, tuning, textureSlots, lights);
    }
    UploadPendingFlareTextures(textureSlots, pass);
    return lights;
}

}  // namespace rs::app
