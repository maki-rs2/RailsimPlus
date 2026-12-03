//
// LocalLight.h - まわりの面を照らす光源(ローカルライト)のデータと GPU 向けの詰め直し
//
// 光源は灯具(PI の Headlight)と自己発光の面から作る。RailSim II に点光源は無いので、照らす光は追加の見た目として扱い、
// 灯具の強さ・届く距離・角度は灯具の定義(MaxDistance・LensFlare の StartAngle と色)から換算する。
// 灯具は円錐で照らす点の光源、自己発光の面は片面だけが光る長方形の光源にする。
// カメラから送る距離の端では、灯具と自己発光の面に同じ距離減衰を掛ける。
// GPU には依存しない。
//
#pragma once

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <vector>

#include "../../core/Math.h"

namespace rs::render {

struct FlareStyle;
struct HeadlightLight;
struct RenderTuning;

// 換算と送る距離の調整値。RenderTuning の localLight* から作る(LocalLightTuningFrom)。
struct LocalLightTuning {
    bool enabled = true;
    float headlightScale = 1.0f;          // 灯具の光の強さに掛ける全体の倍率
    float illuminanceAtRange = 0.001f;    // 届く距離の地点での明るさ(窓を掛ける前)。強さ = これ × 届く距離²
    float headlightIntensity = 2.0f;      // 灯具の光度(照度 ÷ π の単位で距離1mの値。2.0 ≈ 20万カンデラ)
    float headlightConeScale = 0.85f;     // 灯具の照らす円錐の半角 = StartAngle × これ
    float maxRange = 45.0f;               // 届く距離の上限[m]
    float minDistance = 1.0f;             // 光源のすぐ近くで明るさが発散しないよう、距離をこれより小さく扱わない[m]
    float defaultConeDeg = 25.0f;         // 角度の決まらない灯具の、照らす円錐の半角[度]
    float coneInnerRatio = 0.5f;          // 円錐の半角のうち、明るさが落ち始めるまでの割合(0〜1)
    double distanceFadeRatio = 0.15;      // 送る距離のうち、端で色を0へ落とす区間の割合
    // 自己発光の面(EmissiveClusters.h のまとまり)の光。
    bool emissiveEnabled = true;
    float emissiveScale = 1.0f;           // 面の明るさ = 今の Emissive × テクスチャの色 × 発光の割合 × これ
    float emissiveMaxRange = 9.0f;        // 届く距離の上限[m](影が無いので、壁の裏へ漏れないよう短めにする)
    float emissiveOffset = 0.05f;         // 光源の長方形を面から法線の向きへ浮かせる距離[m](発光面自身と同じ平面を照らさない)
    float emissiveHeadlightExclusion = 0.5f;  // 同じ個体の灯具からこの距離[m]以内のまとまりは光源にしない
    float emissiveCullDistance = 400.0f;  // カメラから灯具と発光面を送る距離[m]
    // マスの番号の一覧のうち、そのマスから見た重要度の順に並べる先頭の件数。霧と画面空間の遮蔽が先頭から数える件数の
    // 大きいほう(照らす計算はマスの全件を足すので、並びによらない)。
    std::uint32_t orderedPerCell = 16;
};

LocalLightTuning LocalLightTuningFrom(const RenderTuning& tuning);

// 光源の形。GPU では、長方形の directionCosOuter.w を余弦の範囲外の印にして見分ける(LocalLightGridShader.h)。
enum class LocalLightShape : std::uint32_t { Spot = 0, Rectangle = 1 };

// 光源1件(ワールド座標)。color は線形RGB。円錐の点の光源は強さ(光度)を、長方形は面の明るさ(輝度)を入れる。
struct LocalLight {
    std::uint64_t key = 0;        // フレームをまたいで同じ光源を見分けるキー(収集側が付ける)
    LocalLightShape shape = LocalLightShape::Spot;
    rs::core::Vec3 position;      // 長方形は中心
    rs::core::Vec3 direction;     // 照らす向き(正規化済み)。長方形は光る面の向き
    rs::core::Vec3 halfU;         // 長方形の半辺(中心から辺まで)。cross(halfU, halfV) は direction の向き
    rs::core::Vec3 halfV;
    float color[3] = {0.0f, 0.0f, 0.0f};
    float intensity = 0.0f;       // 正面から見た強さ(光度)の最大の成分。上限で残す順に使う
    float range = 0.0f;           // この距離で明るさが0になる[m]。長方形は長方形のいちばん近い点から測る
    float cosOuter = 0.0f;        // 円錐の外側(ここで0)の余弦
    float cosInner = 1.0f;        // 円錐の内側(ここから全部)の余弦
};

// 灯具の光のうち、フレアのスタイルだけで決まる部分(色の色味と円錐の余弦)。スタイルが同じ灯具で使い回せる。
struct HeadlightLightLook {
    float color[3] = {1.0f, 1.0f, 1.0f};  // 明るい成分を1にそろえた線形RGB
    float cosOuter = 0.0f;
    float cosInner = 1.0f;
};

HeadlightLightLook MakeHeadlightLightLook(const FlareStyle* style, const LocalLightTuning& tuning);

// 灯具1件を光源にする。届く距離が0以下の灯具は range=0 で返す(振り分けで捨てる)。
// look は MakeHeadlightLightLook(headlight.style) の値。省いた版はその場で求める。
LocalLight MakeHeadlightLocalLight(const HeadlightLight& headlight, const LocalLightTuning& tuning,
                                   const HeadlightLightLook& look);
LocalLight MakeHeadlightLocalLight(const HeadlightLight& headlight, const LocalLightTuning& tuning);

// 光源の位置が、カメラから送る距離の内側か(格子へ入れる候補の条件)。
bool LocalLightWithinCullDistance(const rs::core::Vec3& position, const rs::core::Vec3& cameraPos, double cullDistance);

// 自己発光のまとまり1件を長方形の光源にする。position・normal・halfU・halfV はワールド座標
// (normal は正規化済みでなくてよい)。radiance は 今の Emissive × テクスチャの色 × 発光の割合 × 面積
// (調整値の倍率を掛ける前)で、面の明るさは これ ÷ 長方形の面積 にする。
// 届く距離は 強さ と illuminanceAtRange から逆算し、emissiveMaxRange で切る。
LocalLight MakeEmissiveLocalLight(std::uint64_t key, const rs::core::Vec3& position, const rs::core::Vec3& normal,
                                  const rs::core::Vec3& halfU, const rs::core::Vec3& halfV, const float radiance[3],
                                  const LocalLightTuning& tuning);

// 光源がカメラの位置に届ける明るさの目安(上限で残す順に使う)。
double LocalLightImportance(const LocalLight& light, const rs::core::Vec3& cameraPos, double minDistance);

// 地面の格子とバッファの固定上限。
inline constexpr std::uint32_t kLocalLightLimit = 2048;
inline constexpr std::uint32_t kLocalLightGridSide = 128;
inline constexpr std::uint32_t kLocalLightCellLimit = 64;
inline constexpr std::uint32_t kLocalLightCellCount = kLocalLightGridSide * kLocalLightGridSide;

struct LocalLightGridGeometry {
    double originX = 0.0;
    double originZ = 0.0;
    double cellSize = 0.0;
};

struct LocalLightCell {
    std::uint32_t start = 0;
    std::uint32_t count = 0;
};
static_assert(sizeof(LocalLightCell) == 8, "HLSL のマスの見出しは8バイト");

struct LocalLightGrid {
    LocalLightGridGeometry geometry;
    std::vector<LocalLight> lights;  // カメラから見た重要度の高い順(マスの中の並びは、そのマスから見た重要度の順)
    std::vector<LocalLightCell> cells;  // 光の入らないマスは0件
    std::vector<std::uint32_t> touched;  // 光の入ったマスの番号
    std::vector<std::uint32_t> indices;
    std::uint32_t droppedCount = 0;  // 総数の上限で捨てた光源数
    std::uint32_t maxCellCount = 0;
    std::uint32_t overflowCount = 0; // マスの上限で入らなかった光源とマスの組の数
};

LocalLightGridGeometry MakeLocalLightGridGeometry(const rs::core::Vec3& cameraPos, double cullDistance);
// 格子外は -1。格子内は z * side + x。
int LocalLightCellIndex(const LocalLightGridGeometry& grid, double x, double z);
double LocalLightDistanceFade(double distance, double cullDistance, double fadeRatio);
LocalLightGrid BuildLocalLightGrid(const std::vector<LocalLight>& candidates, const rs::core::Vec3& cameraPos,
                                   const LocalLightTuning& tuning);

// 格子を毎フレーム作り直す。作業用の配列と結果を持ち続けて、確保とマスの見出しのゼロ埋めをフレームごとにしない。
// 候補は複数の一覧から受け取る(並びは、一覧を順につないだもの)。結果は BuildLocalLightGrid と同じ。
class LocalLightGridBuilder {
public:
    const LocalLightGrid& Build(std::initializer_list<std::span<const LocalLight>> candidates,
                                const rs::core::Vec3& cameraPos, const LocalLightTuning& tuning);

private:
    struct Ranked {
        const LocalLight* light;
        double importance;
        std::uint32_t order;  // 候補の並びでの位置(重要度が同じときの順)
    };
    struct CellPair {
        std::uint32_t cell;
        std::uint32_t light;
        std::uint32_t rank;
    };
    struct CellCandidate {
        std::uint32_t rank;
        std::uint32_t light;
        std::uint64_t key;
    };
    LocalLightGrid grid_;
    std::vector<Ranked> ranked_;
    std::vector<CellPair> pairs_;
    std::vector<CellCandidate> byCell_;
};

// GPU へ渡す光源1件。HLSL の LoadLocalLight(LocalLightGridShader.h)と並びを一致させる。
struct LocalLightGpu {
    float positionRange[4];      // xyz=位置(長方形は中心) w=判定用半径(range + 中心から長方形の隅までの距離)
    float directionCosOuter[4];  // xyz=照らす向き w=円錐の外側の余弦、長方形は2(余弦の範囲外で識別)
    float colorCosInner[4];      // xyz=色×カメラからの距離減衰 w=円錐の内側の余弦
    float params[4];             // x=最小距離の2乗 y=長方形の面積 z=本来の届く距離 w=長方形と同じ面積の円の半径
    float halfU[4];              // xyz=長方形の半辺 w=その長さ(円錐の点の光源は0)
    float halfV[4];
};
static_assert(sizeof(LocalLightGpu) == 96, "HLSL の kLocalLightStride は96バイト");
static_assert(offsetof(LocalLightGpu, directionCosOuter) == 16, "早期判定の向きは先頭の次の16バイト");
static_assert(offsetof(LocalLightGpu, params) == 48, "HLSL の形と本来の届く距離は48バイト目から");

std::vector<LocalLightGpu> PackLocalLights(const std::vector<LocalLight>& lights, const rs::core::Vec3& cameraPos,
                                         const LocalLightTuning& tuning);

} // namespace rs::render
