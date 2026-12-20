//
// StaticMeshVariantSet.h - 静的インスタンス化用の「_CAMDISTバンドごとに焼いたメッシュ」の集合
//
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "../../core/Math.h"
#include "../../plugins/load/PluginRenderDefinition.h"
#include "../../render/mesh/Mesh.h"
#include "EmissiveSource.h"
#include "StaticHeadlight.h"
#include "ViewFacing.h"

namespace rs::app {

// バンド開始値bandStartが入るバンドの番号。bandStartsに無い値は直近下のバンド、先頭より小さい値は
// 先頭のバンド。bandStartsが空なら0。
size_t BandIndexOfStart(const std::vector<int32_t>& bandStarts, int32_t bandStart);

// 定義単位のバッチで描くときの、バリアント1つぶんのデータ。焼いた組の状態で1回だけ解く。
struct StaticVariantDraw {
    // 定義から解いた行(選ばれた候補と、行の材質)。
    rs::legacy_plugin::PluginRenderRow row;
    // パーツ定義の添字順の姿勢。可動部が無ければ定義の行列、あれば目標まで進め切った姿勢。
    std::vector<rs::core::Mat4> partWorlds;
    // 外接球の半径(モデル原点から)。パーツ定義の姿勢の位置まで含むので、パーツごとの原点を中心にしても収まる。
    float boundRadius = 0.0f;

    // バリアントの範囲(原点から最も遠い角)に、パーツ定義の姿勢の位置の最大を足して boundRadius を決める。
    // バッチの外接球はパーツごとの原点を中心に取るので、そこから個体のどの点までも収まる値にする。
    void SetBoundRadius(const float aabbMin[3], const float aabbMax[3]);

    // 同じ行(選ばれた候補と行の材質)を、描くパーツが同じ姿勢で描くか。姿勢はビット列で比べる。
    bool DrawsSameAs(const StaticVariantDraw& other) const;
};

// 1フォルダ+スイッチ確定値につき1つ。バンド(_CAMDIST)と共有状態(_NIGHT/_SEASON/_SHADOW/_ENVMAP)の
// 組ごとに焼いたメッシュを、焼き上がりが同一のものを1つにまとめて持つ。どちらも参照しない
// プラグインでは bandStarts が空・sharedStateMask が0で variants が1個。
struct StaticMeshVariantSet {
    // _CAMDISTを参照しない場合は空。参照する場合はPluginSession::CamDistBandStarts()の
    // コピー(昇順・重複なし)。
    std::vector<int32_t> bandStarts;
    // 参照している共有状態の軸のビットマスク(SharedStateAxesのkSharedStateAxesの添字がビット番号)。
    // 参照しなければ0。
    uint32_t sharedStateMask = 0;
    // 焼き上がりが異なるバリアントの範囲と空かどうかの一覧。全パーツ非表示のバンドも有効な要素。
    // バリアントの数・空・範囲は、定義単位で描く組かどうかによらず、ここを見る(VariantCount など)。
    std::vector<rs::legacy_plugin::PluginRenderRowBounds> variantBounds;
    // variantBounds と同じ並びの、焼いたメッシュ。定義単位で描く組(DrawsByDefinition)では持たず、空。
    // 定義単位で描かない組(定義が無い・StretchZY を持つ)だけが焼いたメッシュで描く。
    std::vector<rs::render::Mesh> variants;
    // (状態スロット, バンド)→variantsの添字。添字は「状態スロット×BandCount()+バンド番号」。
    // 長さは状態スロット数×BandCount()。バンドも共有状態も参照しないときは空でもよい
    // (その場合の添字は常に0)。
    std::vector<uint32_t> variantOfBand;
    // (状態スロット, バンド)ごとの、点灯条件が真の灯具。添字は variantOfBand と同じ作り方
    // (状態スロット×BandCount()+バンド番号)。灯具が無い組は nullptr。静的バッチ側の灯具のレンズフレアが使う
    // (StaticHeadlightRoster)。共有するのは、キャッシュを切り詰めても個体の一覧が灯具を持ち続けられるように。
    std::vector<std::shared_ptr<const std::vector<StaticHeadlight>>> headlightsOfVariant;
    // (状態スロット, バンド)ごとの、自己発光の面の光源の元(個体の座標)。添字は headlightsOfVariant と同じ。
    // 発光する面が無い組は nullptr。共有する理由も灯具と同じ。
    std::vector<std::shared_ptr<const EmissiveSourceSet>> emissiveOfVariant;

    // 焼いたセッションの定義単位の描画データ。作っていないプラグインでは nullptr。
    std::shared_ptr<const rs::legacy_plugin::PluginRenderDefinition> definition;
    // 焼き込みの姿勢がスイッチ値で変わる可動部(Move/Rotate)を持つか。
    bool hasMovableParts = false;
    // variantBounds と同じ並びの、定義単位で描くためのデータ。定義単位で描かない組(定義が無い・StretchZY を持つ)では
    // 空の配列。空のバリアントでは、その要素の partWorlds が空。
    // 同じ個体の複数の仮のバッチが共有するので shared_ptr で持つ。
    std::vector<std::shared_ptr<StaticVariantDraw>> drawOfVariant;

    // 定義単位のバッチで描く組か。孤立 Pier・定義の無い組・StretchZY を持つ組は、バリアント別のバッチで描く。
    bool DrawsByDefinition() const {
        return definition != nullptr && !definition->hasStretchZy && drawOfVariant.size() == VariantCount();
    }

    // バリアントの数。
    size_t VariantCount() const { return variantBounds.size(); }
    // バリアント i が何も描かないか(全パーツ非表示)。
    bool VariantEmpty(size_t i) const { return variantBounds[i].drawsNothing; }
    // 全バリアントが何も描かないか。
    bool AllVariantsEmpty() const;
    // 最初の空でないバリアントの添字。全部空なら nullopt(ピッキングとハイライトの用途)。
    std::optional<size_t> FirstDrawnVariant() const;
    // バリアント i のメッシュ。定義単位で描かない組は焼いたメッシュの写し、定義単位で描く組は行と姿勢から
    // 組み立てる(都度作るので、持ち続けない)。空のバリアントは空のメッシュ。
    rs::render::Mesh BuildVariantMesh(size_t i) const;

    bool ReferencesCamDist() const { return !bandStarts.empty(); }
    // どれかの組に灯具があるか。
    bool HasAnyHeadlight() const;
    // どれかの組に、照らす光の元(灯具か自己発光の面)があるか。
    bool HasAnyLocalLight() const;
    bool ReferencesSharedState() const { return sharedStateMask != 0; }

    // バンドの個数。_CAMDISTを参照しない場合は1。
    size_t BandCount() const { return bandStarts.empty() ? 1 : bandStarts.size(); }

    // 配置ごと・状態ごとにバッチを切り替える対象か。バリアントが2個以上で、
    // _CAMDISTを参照するか共有状態を参照する(共有状態の軸は取りうる値が必ず2通り以上)。
    // 偽なら、全配置が1つのバッチ(または共有状態によらず同じメッシュ)で済む。
    bool NeedsVariantSwitching() const {
        return VariantCount() > 1 && (ReferencesCamDist() || ReferencesSharedState());
    }

    // 値があれば、描くメッシュがある組はこの中心でカメラ・光の方を向く(配置の行列を基準姿勢に合わせて作り直す)。
    std::optional<ViewFacing> facing;

    // 配置を StaticBandedSceneryInstances に預けて、行列の積み直しを受ける対象か。
    // 偽なら、配置の行列を1回積むだけでよい。
    bool NeedsMembers() const { return NeedsVariantSwitching() || facing.has_value(); }

    // 状態スロットstateSlotとバンド開始値bandStartに対応するvariantsの添字。bandStartsに
    // 無い値は直近下のバンドとして扱い、先頭より小さい値は先頭のバンドとして扱う。
    // _CAMDISTを参照しない場合はbandStartを見ない。表の範囲外なら0。
    size_t VariantIndex(size_t stateSlot, int32_t bandStart) const;

    // 状態スロット0でのVariantIndex(_CAMDISTだけを参照するときの引き)。
    size_t VariantIndexForBandStart(int32_t bandStart) const { return VariantIndex(0, bandStart); }
};

// 2つのメッシュが頂点・インデックス・サブメッシュ・マテリアルまで完全に同一か。
// 浮動小数はビット列で比べる(別物を同一とみなす誤判定を出さない側に倒す)。
bool MeshesIdentical(const rs::render::Mesh& a, const rs::render::Mesh& b);

} // namespace rs::app
