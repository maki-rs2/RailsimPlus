#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "../../core/Math.h"
#include "../../render/mesh/Mesh.h"
#include "CandidateLayout.h"
#include "runtime/AnimationRuntime.h"
#include "runtime/MaterialRuntime.h"
#include "../schema/PluginSchema.h"

namespace rs::legacy_plugin {

struct LoadedPlugin;
class EmissiveClusterSet;

struct PluginRenderDefinition {
    // 読み込み元(フォルダと定義ファイル)のキー。計測の表の鍵や、ログの名前に使う。
    std::string sourceKey;
    // 定義の識別キー。sourceKey に、この定義を作った解析キャッシュの世代を足したもの。プラグインのファイルを
    // 書き換えて読み直すと、同じ sourceKey でも別の定義になるので、バッチや行のジオメトリのキーはこちらから作る。
    std::string identityKey;
    rs::render::Mesh mesh;
    std::shared_ptr<const CandidateLayout> layout;
    std::vector<rs::legacy_pi::ModelPart> parts;
    // 配置表の候補順。基本材質は候補ごとに異なる。
    std::vector<PartMaterialRuntime> materials;
    std::vector<PartAnimationRuntime> animations;
    std::vector<uint32_t> dynamicMaterialIndices;
    // 全候補の発光面のまとまり(座標は partIndex=パーツ定義の添字、materialIndex=結合メッシュの材質の番号)。
    // 読み込んだあとにワーカーが作る(Ready() が真になるまで空)。発光しうる材質が無い定義と、
    // StretchZY を含む定義(組み立てから描く)は nullptr。
    std::shared_ptr<EmissiveClusterSet> emissiveClusters;
    double buildMilliseconds = 0;
    size_t bufferBytes = 0;
    bool hasStretchZy = false;
};

struct PluginRenderRow {
    static constexpr int kHidden = -2;
    // -1 は基本モデル、0 以上は候補。非表示は kHidden。
    std::vector<int> selectedCandidates;
    // 非表示候補も含めて、条件で選ばれた元の候補番号を残す。
    std::vector<int> candidateIndices;
    struct Part {
        int partDefIndex = -1;
        int variantIndex = -1;
        size_t materialFirst = 0; // 結合バッファの材質番号
        size_t candidateLayoutIndex = 0;
        std::vector<rs::render::Material> materials;
    };
    std::vector<Part> parts;
};

// 行が描くものの範囲(パーツの姿勢を掛けたあとのローカル空間の AABB)と、何も描かないか。
struct PluginRenderRowBounds {
    // 描く頂点・索引が無い(全パーツ非表示など)。焼いたメッシュの Empty() と同じ条件。
    bool drawsNothing = false;
    float aabbMin[3] = {};
    float aabbMax[3] = {};
};

// パーツ1つの、姿勢を掛ける前(パーツのローカル空間)の頂点の範囲。頂点が無ければ valid=false。
struct PluginPartBounds {
    float min[3] = {};
    float max[3] = {};
    bool valid = false;
};

// 行が描く頂点・索引が無い(全パーツ非表示など)。焼いたメッシュの Empty() と同じ条件。
bool RowDrawsNothing(const PluginRenderDefinition& definition, const PluginRenderRow& row);

// 行が選んだ候補の頂点を、パーツ定義の添字ごとに分けた範囲(戻り値の長さは partCount)。
// 姿勢は掛けない。行に無いパーツ・partCount 以上の添字は valid=false のまま。
std::vector<PluginPartBounds> ComputeRowPartBounds(const PluginRenderDefinition& definition,
                                                   const PluginRenderRow& row, size_t partCount);

// partWorlds はパーツ定義の添字順の姿勢(PluginRenderRow::Part::partDefIndex で引く)。
// 範囲は、行が選んだ候補の頂点を姿勢で動かした位置から求める(静的な焼き込みの AABB と同じ値)。
PluginRenderRowBounds ComputeRowBounds(const PluginRenderDefinition& definition, const PluginRenderRow& row,
                                       std::span<const rs::core::Mat4> partWorlds);

// 行が描く頂点を、パーツの姿勢で動かした位置にして順に渡す。
using RowPositionVisitor = std::function<void(const float position[3])>;
void ForEachRowBakedPosition(const PluginRenderDefinition& definition, const PluginRenderRow& row,
                             std::span<const rs::core::Mat4> partWorlds, const RowPositionVisitor& visitor);

// BuildRowMesh の材質の対応表で、行のメッシュに無い結合メッシュの材質の番号。
inline constexpr uint32_t kRowMaterialUnmapped = UINT32_MAX;

// 行が選んだ候補の頂点・索引を、パーツの姿勢で焼いたメッシュ(静的な焼き込みの結果と同じ形)。
// 材質は行の材質で、並びは行のパーツの順(パーツ定義の添字の昇順)。
// partWorlds が空なら、姿勢は掛けない(頂点の partIndex はパーツ定義の添字のまま)。
// materialMap を渡すと、結合メッシュの材質の番号(PluginRenderRow::Part::materialFirst 基準)から、
// 行のメッシュの材質の番号への対応表(長さは definition.mesh.materials.size())を入れる。行に無い番号は
// kRowMaterialUnmapped。
rs::render::Mesh BuildRowMesh(const PluginRenderDefinition& definition, const PluginRenderRow& row,
                              std::span<const rs::core::Mat4> partWorlds,
                              std::vector<uint32_t>* materialMap = nullptr);

// definition の発光面のまとまりを、ワーカーで作り始める(emissiveClusters を入れる)。
void StartDefinitionEmissiveClusters(PluginRenderDefinition& definition);

std::shared_ptr<const PluginRenderDefinition> BuildPluginRenderDefinition(
    const LoadedPlugin& plugin, const std::string& sourceKey, const std::string& identityKey = std::string());
PluginRenderRow ResolvePluginRenderRow(const PluginRenderDefinition& definition,
    const rs::legacy_pi::ActiveTriggers& active, float dayAlpha, bool runtimeEvaluated,
    const RuntimeTextureSwitches& runtimeTextureSwitches = {});

} // namespace rs::legacy_plugin
