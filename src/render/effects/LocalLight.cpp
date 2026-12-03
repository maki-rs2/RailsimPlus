#include "LocalLight.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>

#include "HeadlightFlare.h"
#include "../postprocess/TonemapMath.h"
#include "../resource/RenderTuning.h"

namespace rs::render {

namespace {

using rs::core::Vec3;

// StartAngle が0に近い灯具は角度が決まらないので、既定の角度を使う(余弦がこれより1に近いとき)。
constexpr float kDegenerateConeCos = 0.9999f;
// 長方形は円錐を使わない。余弦の範囲外の値で、先頭32バイトから形を判別できるようにする。
constexpr float kRectangleConeMarker = 2.0f;

float DegToCos(float degrees) { return std::cos(degrees * std::numbers::pi_v<float> / 180.0f); }

// 光の色。レンズフレアの最初の要素(光源の位置に置く要素)の内側の色を線形にして、明るい成分を1にそろえる
// (明るさは強さで決めるので、色は色味だけを使う)。要素が無い・黒のときは白。
void HeadlightColor(const FlareStyle* style, float out[3]) {
    out[0] = out[1] = out[2] = 1.0f;
    if (!style || style->elements.empty()) return;
    const FlareColor& c = style->elements.front().innerColor;
    const float linear[3] = {SrgbToLinear(std::clamp(c.r, 0.0f, 1.0f)), SrgbToLinear(std::clamp(c.g, 0.0f, 1.0f)),
                             SrgbToLinear(std::clamp(c.b, 0.0f, 1.0f))};
    const float peak = std::max({linear[0], linear[1], linear[2]});
    if (peak <= 0.0f) return;
    for (int i = 0; i < 3; ++i) out[i] = linear[i] / peak;
}

// 照らす円錐の半角[ラジアン]。レンズフレアが見える角度(StartAngle)を使う。
float HeadlightConeHalfAngle(const FlareStyle* style, const LocalLightTuning& tuning) {
    const float startCos = style ? style->startCos : 1.0f;
    if (startCos >= kDegenerateConeCos) return tuning.defaultConeDeg * std::numbers::pi_v<float> / 180.0f;
    return std::acos(std::clamp(startCos, -1.0f, 1.0f)) * tuning.headlightConeScale;
}

float MaxComponent(const float rgb[3]) { return std::max({rgb[0], rgb[1], rgb[2]}); }

double DistanceSquared(const Vec3& a, const Vec3& b) {
    const double x = static_cast<double>(a.x) - b.x;
    const double y = static_cast<double>(a.y) - b.y;
    const double z = static_cast<double>(a.z) - b.z;
    return x * x + y * y + z * z;
}

double LightReach(const LocalLight& light) {
    const rs::core::DVec3 u{light.halfU.x, light.halfU.y, light.halfU.z};
    const rs::core::DVec3 v{light.halfV.x, light.halfV.y, light.halfV.z};
    return light.range + rs::core::Length(u) + rs::core::Length(v);
}

// GPU の早期判定の半径。中心から長方形の隅までの距離を足す(長方形の点のうち中心からいちばん遠いのは隅なので、
// 半径の外の画素は、長方形のいちばん近い点からも届く距離の外)。円錐の点の光源は届く距離のまま。
double LightGpuReach(const LocalLight& light) {
    const rs::core::DVec3 u{light.halfU.x, light.halfU.y, light.halfU.z};
    const rs::core::DVec3 v{light.halfV.x, light.halfV.y, light.halfV.z};
    return light.range + std::max(rs::core::Length(rs::core::Add(u, v)), rs::core::Length(rs::core::Sub(u, v)));
}

// 光源が、自分の平面の表側(direction の向き)だけを照らすか。形ごとの表で持つ。長方形は常に表側だけ。
// 円錐の点の光源は、外側の半角が90°以下(余弦が0以上)なら円錐が表側に収まる。向きの無い光は判定しない。
constexpr bool kFrontOnlyByShape[] = {false, true};
// 表側の判定の余裕[m](GPU は float、こちらは double で計算するため)。
constexpr double kFrontSideMarginM = 0.01;

bool LightsFrontOnly(const LocalLight& light) {
    if (Vec3::Dot(light.direction, light.direction) <= 0.0f) return false;
    return kFrontOnlyByShape[static_cast<std::uint32_t>(light.shape)] || light.cosOuter >= 0.0f;
}

// 光源が届きうるマスを、格子の行(z が同じ並び)ごとの区間で訪れる。visit にはマスの番号と、光源からマスの四角までの
// 水平の距離²を渡す。格子外の光源はマスへ入れない。
// - 判定用半径の円とマスの四角が重なるマス: 行のマスの z の範囲から光源までの距離を dz とすると、x の距離が
//   √(半径² − dz²) 以内のマスで、行の中では連続した区間になる。
// - 表側だけを照らす光は、半径の球の中にマスの柱の表側の点があるマスだけ。水平の内積はマスの隅のどれかで最大、
//   高さは半径の分だけ動けるとして多めに見積もる。行の中では内積が x について一方向に変わるので、片側の境目が1つ決まる。
// シェーダは半径の外と裏側(円錐の外)を0にするので、ここで外したマスの画素は、その光に照らされない。
// 格子の番号への切り捨て・切り上げ(毎フレーム光源とマスの数だけ呼ぶので、std::floor の関数呼び出しを避ける)。
// 値は送る距離の内側の光源から求めるので int に収まる。
int FloorToInt(double v) {
    const int i = static_cast<int>(v);
    return i - (static_cast<double>(i) > v ? 1 : 0);
}

int CeilToInt(double v) {
    const int i = static_cast<int>(v);
    return i + (static_cast<double>(i) < v ? 1 : 0);
}

template <typename Visitor>
void VisitLightCells(const LocalLight& light, const LocalLightGridGeometry& grid, Visitor visit) {
    const double reach = LightReach(light);
    const double size = grid.cellSize;
    const double inverseSize = 1.0 / size;
    const double px = light.position.x, pz = light.position.z;
    constexpr int kLast = static_cast<int>(kLocalLightGridSide) - 1;
    const int zFrom = std::max(0, FloorToInt((pz - reach - grid.originZ) * inverseSize));
    const int zTo = std::min(kLast, FloorToInt((pz + reach - grid.originZ) * inverseSize));
    if (zFrom > zTo) return;
    const bool frontOnly = LightsFrontOnly(light);
    const double hx = light.direction.x, hz = light.direction.z;
    const double frontLimit = -kFrontSideMarginM - std::abs(static_cast<double>(light.direction.y)) * reach;
    for (int z = zFrom; z <= zTo; ++z) {
        const double z0 = grid.originZ + z * size;
        const double dz = std::max(0.0, std::max(z0 - pz, pz - (z0 + size)));
        const double halfWidthSq = reach * reach - dz * dz;
        if (halfWidthSq < 0.0) continue;
        const double halfWidth = std::sqrt(halfWidthSq);
        int xFrom = FloorToInt((px - halfWidth - grid.originX) * inverseSize);
        int xTo = FloorToInt((px + halfWidth - grid.originX) * inverseSize);
        if (frontOnly) {
            // 表側の条件: max(hx × (マスの x の端 − px)) + rowFront > frontLimit。
            const double rowFront = std::max(hz * (z0 - pz), hz * (z0 + size - pz));
            const double need = frontLimit - rowFront;
            if (hx > 0.0) {
                xFrom = std::max(xFrom, FloorToInt((px + need / hx - grid.originX) * inverseSize));
            } else if (hx < 0.0) {
                xTo = std::min(xTo, CeilToInt((px + need / hx - grid.originX) * inverseSize) - 1);
            } else if (rowFront <= frontLimit) {
                continue;
            }
        }
        xFrom = std::max(xFrom, 0);
        xTo = std::min(xTo, kLast);
        for (int x = xFrom; x <= xTo; ++x) {
            const double x0 = grid.originX + x * size;
            const double dx = std::max(0.0, std::max(x0 - px, px - (x0 + size)));
            visit(static_cast<std::uint32_t>(z) * kLocalLightGridSide + static_cast<std::uint32_t>(x), dx * dx + dz * dz);
        }
    }
}

// マスの中で光を並べる順の鍵。重要度の高い順、同点はキーの小さい順になるように、整数の比較だけで並べられる形にする
// (重要度は正の float なので、ビット列を反転すると昇順が重要度の降順になる)。
std::uint32_t ImportanceRank(double importance) {
    return ~std::bit_cast<std::uint32_t>(static_cast<float>(std::max(importance, 0.0)));
}

} // namespace

LocalLightTuning LocalLightTuningFrom(const RenderTuning& tuning) {
    LocalLightTuning out;
    out.enabled = tuning.localLightEnabled;
    out.headlightScale = tuning.localLightHeadlightScale;
    out.illuminanceAtRange = tuning.localLightIlluminanceAtRange;
    out.headlightIntensity = tuning.localLightHeadlightIntensity;
    out.headlightConeScale = tuning.localLightHeadlightConeScale;
    out.maxRange = tuning.localLightMaxRange;
    out.minDistance = tuning.localLightMinDistance;
    out.defaultConeDeg = tuning.localLightDefaultConeDeg;
    out.coneInnerRatio = tuning.localLightConeInnerRatio;
    out.distanceFadeRatio = tuning.localLightDistanceFadeRatio;
    out.emissiveEnabled = tuning.localLightEmissiveEnabled;
    out.emissiveScale = tuning.localLightEmissiveScale;
    out.emissiveMaxRange = tuning.localLightEmissiveMaxRange;
    out.emissiveOffset = tuning.localLightEmissiveOffset;
    out.emissiveHeadlightExclusion = tuning.localLightEmissiveHeadlightExclusion;
    out.emissiveCullDistance = tuning.localLightEmissiveCullDistance;
    out.orderedPerCell = static_cast<std::uint32_t>(
        std::clamp(std::max(tuning.localLightOcclusionMaxLights, tuning.localLightFogMaxLights), 0,
                   static_cast<int>(kLocalLightCellLimit)));
    return out;
}

HeadlightLightLook MakeHeadlightLightLook(const FlareStyle* style, const LocalLightTuning& tuning) {
    HeadlightLightLook look;
    HeadlightColor(style, look.color);
    const float halfAngle = HeadlightConeHalfAngle(style, tuning);
    look.cosOuter = std::cos(halfAngle);
    look.cosInner = std::cos(halfAngle * std::clamp(tuning.coneInnerRatio, 0.0f, 1.0f));
    return look;
}

LocalLight MakeHeadlightLocalLight(const HeadlightLight& headlight, const LocalLightTuning& tuning) {
    return MakeHeadlightLocalLight(headlight, tuning, MakeHeadlightLightLook(headlight.style.get(), tuning));
}

LocalLight MakeHeadlightLocalLight(const HeadlightLight& headlight, const LocalLightTuning& tuning,
                                   const HeadlightLightLook& look) {
    LocalLight light;
    light.key = headlight.key;
    light.position = headlight.position;
    light.direction = headlight.direction.Normalized();
    // 強さはどの灯具も同じ光度(MaxDistance はフレアの見える距離で、明るさの根拠にならない)。
    // 届く距離は、窓を掛ける前の明るさが illuminanceAtRange になる距離(逆二乗)。MaxDistance が0以下の灯具は照らさない。
    const float intensity = tuning.headlightIntensity * tuning.headlightScale;
    if (headlight.maxDistance <= 0.0f || intensity <= 0.0f || tuning.illuminanceAtRange <= 0.0f) return light;
    light.range = std::min(std::sqrt(intensity / tuning.illuminanceAtRange), tuning.maxRange);
    for (int i = 0; i < 3; ++i) light.color[i] = look.color[i] * intensity;
    light.intensity = MaxComponent(light.color);
    light.cosOuter = look.cosOuter;
    light.cosInner = look.cosInner;
    return light;
}

LocalLight MakeEmissiveLocalLight(std::uint64_t key, const Vec3& position, const Vec3& normal, const Vec3& halfU,
                                  const Vec3& halfV, const float radiance[3], const LocalLightTuning& tuning) {
    LocalLight light;
    light.key = key;
    light.shape = LocalLightShape::Rectangle;
    light.direction = normal.Normalized();
    light.position = position + light.direction * tuning.emissiveOffset;
    light.halfU = halfU;
    light.halfV = halfV;
    const float area = 4.0f * halfU.Length() * halfV.Length();
    float strength[3];
    for (int i = 0; i < 3; ++i) strength[i] = std::max(radiance[i], 0.0f) * tuning.emissiveScale;
    light.intensity = MaxComponent(strength);
    if (light.intensity <= 0.0f || area <= 0.0f || tuning.illuminanceAtRange <= 0.0f) return light;  // range=0 は振り分けで捨てる
    // 面の明るさ(輝度)。遠くでは、明るさ × 面積 の強さの点の光源と同じ照らし方になる。
    for (int i = 0; i < 3; ++i) light.color[i] = strength[i] / area;
    // 強さ = illuminanceAtRange × 距離² の逆(灯具と同じ基準)。
    // 遠くでの 照度 ÷ π = 面の明るさ × 面積 ÷ (π × 距離²) が illuminanceAtRange になる距離(灯具と同じ単位)。
    light.range = std::min(std::sqrt(light.intensity / (std::numbers::pi_v<float> * tuning.illuminanceAtRange)),
                           tuning.emissiveMaxRange);
    return light;
}

bool LocalLightWithinCullDistance(const Vec3& position, const Vec3& cameraPos, double cullDistance) {
    return DistanceSquared(position, cameraPos) < cullDistance * cullDistance;
}

double LocalLightImportance(const LocalLight& light, const Vec3& cameraPos, double minDistance) {
    return light.intensity / std::max(DistanceSquared(cameraPos, light.position), minDistance * minDistance);
}

LocalLightGridGeometry MakeLocalLightGridGeometry(const Vec3& cameraPos, double cullDistance) {
    LocalLightGridGeometry grid;
    grid.cellSize = 2.0 * cullDistance / kLocalLightGridSide;
    if (grid.cellSize <= 0.0) return grid;
    grid.originX = std::floor((cameraPos.x - cullDistance) / grid.cellSize) * grid.cellSize;
    grid.originZ = std::floor((cameraPos.z - cullDistance) / grid.cellSize) * grid.cellSize;
    return grid;
}

int LocalLightCellIndex(const LocalLightGridGeometry& grid, double x, double z) {
    if (grid.cellSize <= 0.0) return -1;
    const double cellX = std::floor((x - grid.originX) / grid.cellSize);
    const double cellZ = std::floor((z - grid.originZ) / grid.cellSize);
    if (cellX < 0.0 || cellZ < 0.0 || cellX >= kLocalLightGridSide || cellZ >= kLocalLightGridSide) return -1;
    return static_cast<int>(cellZ) * static_cast<int>(kLocalLightGridSide) + static_cast<int>(cellX);
}

double LocalLightDistanceFade(double distance, double cullDistance, double fadeRatio) {
    if (distance >= cullDistance || cullDistance <= 0.0) return 0.0;
    const double width = cullDistance * std::clamp(fadeRatio, 0.0, 1.0);
    if (width <= 0.0) return 1.0;
    const double t = std::clamp((cullDistance - distance) / width, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

LocalLightGrid BuildLocalLightGrid(const std::vector<LocalLight>& candidates, const Vec3& cameraPos,
                                   const LocalLightTuning& tuning) {
    LocalLightGridBuilder builder;
    return builder.Build({std::span<const LocalLight>(candidates)}, cameraPos, tuning);
}

const LocalLightGrid& LocalLightGridBuilder::Build(std::initializer_list<std::span<const LocalLight>> candidates,
                                                   const Vec3& cameraPos, const LocalLightTuning& tuning) {
    LocalLightGrid& grid = grid_;
    // 前のフレームで光の入ったマスだけを0件へ戻す(ほかのマスは0件のまま)。
    grid.cells.resize(kLocalLightCellCount);
    for (const std::uint32_t c : grid.touched) grid.cells[c] = {};
    grid.touched.clear();
    grid.lights.clear();
    grid.indices.clear();
    grid.droppedCount = 0;
    grid.maxCellCount = 0;
    grid.overflowCount = 0;
    grid.geometry = MakeLocalLightGridGeometry(cameraPos, tuning.emissiveCullDistance);
    if (!tuning.enabled || grid.geometry.cellSize <= 0.0) return grid;

    ranked_.clear();
    const double cullDistance = tuning.emissiveCullDistance;
    std::uint32_t order = 0;
    for (const std::span<const LocalLight> list : candidates) {
        for (const LocalLight& light : list) {
            const std::uint32_t position = order++;
            if (light.range <= 0.0f || !LocalLightWithinCullDistance(light.position, cameraPos, cullDistance)) continue;
            ranked_.push_back({&light, LocalLightImportance(light, cameraPos, tuning.minDistance), position});
        }
    }
    // 重要度の高い順、同点は候補の並びの順(安定な並べ替えと同じ順)。上限を超えるぶんは、並べる前に選り分けて捨てる。
    const auto rankedBefore = [](const Ranked& a, const Ranked& b) {
        return a.importance != b.importance ? a.importance > b.importance : a.order < b.order;
    };
    const std::size_t count = std::min<std::size_t>(ranked_.size(), kLocalLightLimit);
    grid.droppedCount = static_cast<std::uint32_t>(ranked_.size() - count);
    if (ranked_.size() > count) {
        std::nth_element(ranked_.begin(), ranked_.begin() + static_cast<std::ptrdiff_t>(count), ranked_.end(), rankedBefore);
        ranked_.resize(count);
    }
    std::sort(ranked_.begin(), ranked_.end(), rankedBefore);
    grid.lights.reserve(count);
    for (const Ranked& r : ranked_) grid.lights.push_back(*r.light);

    // 光とマスの組を1回たどって集め、マスごとの件数を数える。そのあと、マスごとに連続する位置へ並べ直す
    // (マスの中の並びは光の番号の順)。光の入るマスはごく一部なので、入ったマスの一覧(touched)だけをたどる。
    pairs_.clear();
    const double minDistanceSq = static_cast<double>(tuning.minDistance) * tuning.minDistance;
    for (std::uint32_t i = 0; i < grid.lights.size(); ++i) {
        const LocalLight& light = grid.lights[i];
        VisitLightCells(light, grid.geometry, [&](std::uint32_t cellIndex, double distanceSq) {
            if (grid.cells[cellIndex].count++ == 0) grid.touched.push_back(cellIndex);
            pairs_.push_back({cellIndex, i, ImportanceRank(light.intensity / std::max(distanceSq, minDistanceSq))});
        });
    }
    std::uint32_t offset = 0;
    for (const std::uint32_t c : grid.touched) {
        grid.cells[c].start = offset;
        offset += grid.cells[c].count;
    }
    // 書き込む間は cells[c].start を書き込み位置に使う。
    byCell_.resize(offset);
    for (const CellPair& pair : pairs_) {
        byCell_[grid.cells[pair.cell].start++] = {pair.rank, pair.light, grid.lights[pair.light].key};
    }
    // マスに残すのは、そのマスに届く明るさの上限(強さ ÷ マスまでの距離²)の高い光。照らす計算はマスの全件を足すので
    // 並びによらず、霧と遮蔽は先頭から決まった件数だけを使うので、先頭の orderedPerCell 件だけを重要度の順に並べる。
    // マスの中にある光はどれも距離が最小距離に丸まって同点になるので、同点はフレームをまたいで変わらないキーで決める
    // (カメラからの距離で決めると、カメラが動くたびに残る光が入れ替わってちらつく)。
    const auto ranksBefore = [](const CellCandidate& a, const CellCandidate& b) {
        return a.rank != b.rank ? a.rank < b.rank : a.key < b.key;
    };
    const std::uint32_t ordered = std::min(tuning.orderedPerCell, kLocalLightCellLimit);
    grid.indices.reserve(std::min<std::size_t>(offset, std::size_t{kLocalLightCellCount} * kLocalLightCellLimit));
    for (const std::uint32_t c : grid.touched) {
        LocalLightCell& cell = grid.cells[c];
        const std::uint32_t total = cell.count;
        const std::vector<CellCandidate>::iterator end = byCell_.begin() + cell.start;  // 書き込み位置は、そのマスの終わりまで進んでいる
        const std::vector<CellCandidate>::iterator begin = end - total;
        const std::uint32_t kept = std::min(total, kLocalLightCellLimit);
        if (total > kept) std::nth_element(begin, begin + kept, end, ranksBefore);
        std::partial_sort(begin, begin + std::min(ordered, kept), begin + kept, ranksBefore);
        cell.start = static_cast<std::uint32_t>(grid.indices.size());
        cell.count = kept;
        for (auto it = begin; it != begin + kept; ++it) grid.indices.push_back(it->light);
        grid.overflowCount += total - kept;
        grid.maxCellCount = std::max(grid.maxCellCount, kept);
    }
    return grid;
}

std::vector<LocalLightGpu> PackLocalLights(const std::vector<LocalLight>& lights, const Vec3& cameraPos,
                                         const LocalLightTuning& tuning) {
    std::vector<LocalLightGpu> out;
    out.reserve(lights.size());
    for (const LocalLight& l : lights) {
        const double fade = LocalLightDistanceFade(std::sqrt(DistanceSquared(l.position, cameraPos)),
                                                   tuning.emissiveCullDistance, tuning.distanceFadeRatio);
        LocalLightGpu gpu{};
        gpu.positionRange[0] = l.position.x;
        gpu.positionRange[1] = l.position.y;
        gpu.positionRange[2] = l.position.z;
        gpu.positionRange[3] = static_cast<float>(LightGpuReach(l));
        gpu.directionCosOuter[0] = l.direction.x;
        gpu.directionCosOuter[1] = l.direction.y;
        gpu.directionCosOuter[2] = l.direction.z;
        const float coneByShape[] = {l.cosOuter, kRectangleConeMarker};
        gpu.directionCosOuter[3] = coneByShape[static_cast<std::uint32_t>(l.shape)];
        for (int i = 0; i < 3; ++i) gpu.colorCosInner[i] = static_cast<float>(l.color[i] * fade);
        gpu.colorCosInner[3] = l.cosInner;
        gpu.params[0] = tuning.minDistance * tuning.minDistance;
        gpu.params[2] = l.range;
        gpu.halfU[0] = l.halfU.x;
        gpu.halfU[1] = l.halfU.y;
        gpu.halfU[2] = l.halfU.z;
        gpu.halfV[0] = l.halfV.x;
        gpu.halfV[1] = l.halfV.y;
        gpu.halfV[2] = l.halfV.z;
        // 長方形の大きさは、画素ごとに求め直さないよう CPU で求めて詰める(円錐の点の光源は0)。
        const float uLength = l.halfU.Length();
        const float vLength = l.halfV.Length();
        const float area = 4.0f * uLength * vLength;
        gpu.halfU[3] = uLength;
        gpu.halfV[3] = vLength;
        gpu.params[1] = area;
        gpu.params[3] = std::sqrt(area / std::numbers::pi_v<float>);
        out.push_back(gpu);
    }
    return out;
}

} // namespace rs::render
