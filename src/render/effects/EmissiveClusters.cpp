#include "EmissiveClusters.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <set>
#include <tuple>
#include <unordered_map>
#include <utility>

#include "../postprocess/TonemapMath.h"

namespace rs::render {

namespace {

// 頂点を同じ位置とみなす格子の大きさ[m](UV の継ぎ目で分かれた同じ位置の頂点をつなぐ)。
constexpr double kWeldGridM = 0.001;
// 面の向きへ射影した面積が、広げた面積のこの割合より小さいまとまり(両面の板・閉じた箱や筒・左右を回り込む枠など)は、
// 光る向きが決まらないので光源にしない。どれか1枚の三角形の向きで代用すると、内装の面が外向きの光になり、車体の外側を照らしてしまう。
constexpr double kMinProjectedRatio = 0.05;
// 長方形の半辺の下限[m](細い帯で、片方の向きの広がりがほぼ0になるのを避ける)。
constexpr double kMinHalfExtentM = 0.01;
// 長方形の隅が、まとまりの頂点を囲む箱からはみ出してよい幅[m](丸めの誤差と、半辺の下限で太らせた分)。
constexpr double kRectangleSlackM = 0.02;
// 輝度の係数(リニア RGB、Rec.709)。
constexpr float kLumaR = 0.2126f, kLumaG = 0.7152f, kLumaB = 0.0722f;

struct Triangle {
    std::uint32_t i0 = 0, i1 = 0, i2 = 0;
    std::uint32_t materialIndex = 0;
    std::uint32_t partIndex = 0;
    double centroid[3] = {0.0, 0.0, 0.0};
    double normal[3] = {0.0, 0.0, 0.0};  // 面積の2倍の長さ(外積のまま)
    double area = 0.0;
};

class UnionFind {
public:
    explicit UnionFind(std::size_t n) : parent_(n) { std::iota(parent_.begin(), parent_.end(), 0); }
    std::size_t Find(std::size_t x) {
        while (parent_[x] != x) {
            parent_[x] = parent_[parent_[x]];
            x = parent_[x];
        }
        return x;
    }
    void Unite(std::size_t a, std::size_t b) { parent_[Find(a)] = Find(b); }

private:
    std::vector<std::size_t> parent_;
};

using WeldKey = std::tuple<std::uint32_t, std::uint32_t, long long, long long, long long>;

WeldKey MakeWeldKey(const Triangle& t, const MeshVertex& v) {
    return {t.materialIndex, t.partIndex, std::llround(v.pos[0] / kWeldGridM), std::llround(v.pos[1] / kWeldGridM),
            std::llround(v.pos[2] / kWeldGridM)};
}

// 対象の submesh。半透明の分け描き(AlphaSplit)は同じ範囲を2つの submesh で持つので、範囲ごとに1つだけ返す。
std::vector<const SubMesh*> CandidateSubmeshes(const Mesh& mesh, const std::vector<bool>& candidateMaterials) {
    std::vector<const SubMesh*> out;
    std::set<std::pair<std::uint32_t, std::uint32_t>> seen;
    for (const SubMesh& sub : mesh.submeshes) {
        if (sub.materialIndex >= candidateMaterials.size() || !candidateMaterials[sub.materialIndex]) continue;
        if (!seen.insert({sub.materialIndex, sub.indexOffset}).second) continue;
        if (static_cast<std::uint64_t>(sub.indexOffset) + sub.indexCount > mesh.indices.size()) continue;
        out.push_back(&sub);
    }
    return out;
}

std::vector<Triangle> CollectTriangles(const Mesh& mesh, const std::vector<bool>& candidateMaterials) {
    std::vector<Triangle> triangles;
    for (const SubMesh* candidate : CandidateSubmeshes(mesh, candidateMaterials)) {
        const SubMesh& sub = *candidate;
        const std::uint64_t end = static_cast<std::uint64_t>(sub.indexOffset) + sub.indexCount;
        for (std::uint64_t k = sub.indexOffset; k + 3 <= end; k += 3) {
            Triangle t;
            t.i0 = mesh.indices[k];
            t.i1 = mesh.indices[k + 1];
            t.i2 = mesh.indices[k + 2];
            if (t.i0 >= mesh.vertices.size() || t.i1 >= mesh.vertices.size() || t.i2 >= mesh.vertices.size()) continue;
            const MeshVertex& a = mesh.vertices[t.i0];
            const MeshVertex& b = mesh.vertices[t.i1];
            const MeshVertex& c = mesh.vertices[t.i2];
            t.materialIndex = sub.materialIndex;
            t.partIndex = a.partIndex;
            double e1[3], e2[3];
            for (int i = 0; i < 3; ++i) {
                e1[i] = static_cast<double>(b.pos[i]) - a.pos[i];
                e2[i] = static_cast<double>(c.pos[i]) - a.pos[i];
                t.centroid[i] = (static_cast<double>(a.pos[i]) + b.pos[i] + c.pos[i]) / 3.0;
            }
            t.normal[0] = e1[1] * e2[2] - e1[2] * e2[1];
            t.normal[1] = e1[2] * e2[0] - e1[0] * e2[2];
            t.normal[2] = e1[0] * e2[1] - e1[1] * e2[0];
            t.area = 0.5 * std::sqrt(t.normal[0] * t.normal[0] + t.normal[1] * t.normal[1] + t.normal[2] * t.normal[2]);
            if (t.area <= 0.0) continue;
            triangles.push_back(t);
        }
    }
    return triangles;
}

// 頂点の位置を共有する三角形を同じまとまりにする。戻り値は、まとまりごとの三角形の添字。
std::vector<std::vector<std::size_t>> ConnectTriangles(const Mesh& mesh, const std::vector<Triangle>& triangles) {
    UnionFind sets(triangles.size());
    std::map<WeldKey, std::size_t> firstOwner;
    for (std::size_t t = 0; t < triangles.size(); ++t) {
        for (const std::uint32_t index : {triangles[t].i0, triangles[t].i1, triangles[t].i2}) {
            const auto [it, inserted] = firstOwner.emplace(MakeWeldKey(triangles[t], mesh.vertices[index]), t);
            if (!inserted) sets.Unite(t, it->second);
        }
    }
    std::unordered_map<std::size_t, std::size_t> groupOfRoot;
    std::vector<std::vector<std::size_t>> groups;
    for (std::size_t t = 0; t < triangles.size(); ++t) {
        const std::size_t root = sets.Find(t);
        const auto [it, inserted] = groupOfRoot.emplace(root, groups.size());
        if (inserted) groups.emplace_back();
        groups[it->second].push_back(t);
    }
    return groups;
}

// 広さの上限を超えるまとまりを、上限の大きさの格子(三角形の重心で振り分け)で割る。
std::vector<std::vector<std::size_t>> SplitLargeGroups(const std::vector<Triangle>& triangles,
                                                       std::vector<std::vector<std::size_t>> groups,
                                                       float maxSize) {
    std::vector<std::vector<std::size_t>> out;
    for (std::vector<std::size_t>& group : groups) {
        double lo[3] = {1e300, 1e300, 1e300}, hi[3] = {-1e300, -1e300, -1e300};
        for (const std::size_t t : group) {
            for (int i = 0; i < 3; ++i) {
                lo[i] = std::min(lo[i], triangles[t].centroid[i]);
                hi[i] = std::max(hi[i], triangles[t].centroid[i]);
            }
        }
        const double extent = std::max({hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]});
        if (maxSize <= 0.0f || extent <= maxSize) {
            out.push_back(std::move(group));
            continue;
        }
        std::map<std::tuple<long long, long long, long long>, std::vector<std::size_t>> cells;
        for (const std::size_t t : group) {
            const std::tuple<long long, long long, long long> cell = std::make_tuple(std::llround(std::floor((triangles[t].centroid[0] - lo[0]) / maxSize)),
                                              std::llround(std::floor((triangles[t].centroid[1] - lo[1]) / maxSize)),
                                              std::llround(std::floor((triangles[t].centroid[2] - lo[2]) / maxSize)));
            cells[cell].push_back(t);
        }
        for (auto& [cell, members] : cells) out.push_back(std::move(members));
    }
    return out;
}

double Dot3(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

void Cross3(const double a[3], const double b[3], double out[3]) {
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

// まとまりを、中心 center・単位法線 normal の平面上の長方形に置き換え、半辺を halfU・halfV に入れる。
// 長方形の倍率。長方形の4隅(中心 ± halfU ± halfV)が、まとまりの頂点を囲む軸の向きの箱に収まるように縮める。
// 角を回り込む面や曲がった面を1枚の長方形で置き換えると、長方形が面から離れて形の外(車体の外など)へ出て、
// 外側を照らしてしまうため。
double ScaleIntoBounds(const Mesh& mesh, const std::vector<Triangle>& triangles, const std::vector<std::size_t>& group,
                       const double center[3], const double u[3], const double v[3]) {
    double lo[3] = {1e300, 1e300, 1e300}, hi[3] = {-1e300, -1e300, -1e300};
    for (const std::size_t index : group) {
        const Triangle& tri = triangles[index];
        for (const std::uint32_t vi : {tri.i0, tri.i1, tri.i2}) {
            for (int i = 0; i < 3; ++i) {
                lo[i] = std::min(lo[i], static_cast<double>(mesh.vertices[vi].pos[i]));
                hi[i] = std::max(hi[i], static_cast<double>(mesh.vertices[vi].pos[i]));
            }
        }
    }
    double scale = 1.0;
    for (int i = 0; i < 3; ++i) {
        // 中心から隅までの、この軸の向きのいちばん遠い距離。
        const double reach = std::abs(u[i]) + std::abs(v[i]);
        const double room = std::min(hi[i] - center[i], center[i] - lo[i]) + kRectangleSlackM;
        if (reach > room) scale = std::min(scale, std::max(room, kMinHalfExtentM) / reach);
    }
    return scale;
}

// 面が面の中でいちばん広がる向きを halfU にとり、頂点を囲む大きさから、
// 長方形の面積が area になるように縮める。そのうえで、頂点を囲む箱に収まるまで縮める(ScaleIntoBounds)。
// 光の総量はまとまりの面積で決まるので、縮めても変わらない。
void FitRectangle(const Mesh& mesh, const std::vector<Triangle>& triangles, const std::vector<std::size_t>& group,
                  const double center[3], const double normal[3], double area, float halfU[3], float halfV[3]) {
    // 法線と直交する基底(法線といちばん平行でない座標軸から作る)。
    const double ax[3] = {1.0, 0.0, 0.0}, ay[3] = {0.0, 1.0, 0.0};
    const double* seed = std::abs(normal[0]) < 0.9 ? ax : ay;
    double t[3], b[3];
    Cross3(normal, seed, t);
    const double tLength = std::sqrt(Dot3(t, t));
    for (double& c : t) c /= tLength;
    Cross3(normal, t, b);
    // 面の中の広がり(面の2次モーメントから求める分散)。三角形1枚の ∫x² dA は A/12 × (頂点の x² の和 + 9 × 重心の x²)
    // で、三角形の切り方によらない。
    double sum = 0.0, mx = 0.0, my = 0.0, cxx = 0.0, cyy = 0.0, cxy = 0.0;
    for (const std::size_t index : group) {
        const Triangle& tri = triangles[index];
        double xs[3], ys[3];
        int k = 0;
        for (const std::uint32_t vi : {tri.i0, tri.i1, tri.i2}) {
            const float* pos = mesh.vertices[vi].pos;
            const double d[3] = {pos[0] - center[0], pos[1] - center[1], pos[2] - center[2]};
            xs[k] = Dot3(d, t);
            ys[k] = Dot3(d, b);
            ++k;
        }
        const double gx = (xs[0] + xs[1] + xs[2]) / 3.0, gy = (ys[0] + ys[1] + ys[2]) / 3.0;
        const double w = tri.area, moment = tri.area / 12.0;
        sum += w;
        mx += w * gx;
        my += w * gy;
        cxx += moment * (xs[0] * xs[0] + xs[1] * xs[1] + xs[2] * xs[2] + 9.0 * gx * gx);
        cyy += moment * (ys[0] * ys[0] + ys[1] * ys[1] + ys[2] * ys[2] + 9.0 * gy * gy);
        cxy += moment * (xs[0] * ys[0] + xs[1] * ys[1] + xs[2] * ys[2] + 9.0 * gx * gy);
    }
    mx /= sum;
    my /= sum;
    cxx = cxx / sum - mx * mx;
    cyy = cyy / sum - my * my;
    cxy = cxy / sum - mx * my;
    const double angle = 0.5 * std::atan2(2.0 * cxy, cxx - cyy);
    double u[3], v[3];
    for (int i = 0; i < 3; ++i) u[i] = t[i] * std::cos(angle) + b[i] * std::sin(angle);
    Cross3(normal, u, v);  // cross(u, v) = normal
    // 頂点を囲む大きさ(中心からの両側の広がりの平均)。
    double uLo = 0.0, uHi = 0.0, vLo = 0.0, vHi = 0.0;
    for (const std::size_t index : group) {
        const Triangle& tri = triangles[index];
        for (const std::uint32_t vi : {tri.i0, tri.i1, tri.i2}) {
            const float* pos = mesh.vertices[vi].pos;
            const double d[3] = {pos[0] - center[0], pos[1] - center[1], pos[2] - center[2]};
            uLo = std::min(uLo, Dot3(d, u));
            uHi = std::max(uHi, Dot3(d, u));
            vLo = std::min(vLo, Dot3(d, v));
            vHi = std::max(vHi, Dot3(d, v));
        }
    }
    double hu = std::max(0.5 * (uHi - uLo), kMinHalfExtentM);
    double hv = std::max(0.5 * (vHi - vLo), kMinHalfExtentM);
    const double scale = std::sqrt(area / (4.0 * hu * hv));
    hu = std::max(hu * scale, kMinHalfExtentM);
    hv = std::max(hv * scale, kMinHalfExtentM);
    double fittedU[3], fittedV[3];
    for (int i = 0; i < 3; ++i) {
        fittedU[i] = u[i] * hu;
        fittedV[i] = v[i] * hv;
    }
    const double bound = ScaleIntoBounds(mesh, triangles, group, center, fittedU, fittedV);
    for (int i = 0; i < 3; ++i) {
        halfU[i] = static_cast<float>(fittedU[i] * bound);
        halfV[i] = static_cast<float>(fittedV[i] * bound);
    }
}

// UV の位置の画素(最近傍、繰り返し)をリニアにして返す。
void SampleLinear(const EmissiveImageView& image, float u, float v, float out[3]) {
    const float fu = u - std::floor(u);
    const float fv = v - std::floor(v);
    const std::uint32_t x = std::min(image.width - 1, static_cast<std::uint32_t>(fu * static_cast<float>(image.width)));
    const std::uint32_t y = std::min(image.height - 1, static_cast<std::uint32_t>(fv * static_cast<float>(image.height)));
    const std::uint8_t* p = image.rgba + (static_cast<std::size_t>(y) * image.width + x) * 4;
    for (int i = 0; i < 3; ++i) out[i] = SrgbToLinear(static_cast<float>(p[i]) / 255.0f);
}

struct ColorStats {
    double weighted[3] = {0.0, 0.0, 0.0};
    double weight = 0.0;
    double litArea = 0.0;
};

// 三角形1枚の色を、重心と3頂点の4か所で拾って足す。
void AccumulateTriangleColor(const Mesh& mesh, const Triangle& t, const EmissiveImageView& image,
                             const EmissiveClusterTuning& tuning, ColorStats& stats) {
    const MeshVertex& a = mesh.vertices[t.i0];
    const MeshVertex& b = mesh.vertices[t.i1];
    const MeshVertex& c = mesh.vertices[t.i2];
    const float uvs[4][2] = {{(a.uv[0] + b.uv[0] + c.uv[0]) / 3.0f, (a.uv[1] + b.uv[1] + c.uv[1]) / 3.0f},
                             {a.uv[0], a.uv[1]}, {b.uv[0], b.uv[1]}, {c.uv[0], c.uv[1]}};
    const double sampleArea = t.area / 4.0;
    for (const auto& uv : uvs) {
        float rgb[3];
        SampleLinear(image, uv[0], uv[1], rgb);
        const float luma = kLumaR * rgb[0] + kLumaG * rgb[1] + kLumaB * rgb[2];
        const double w = std::pow(static_cast<double>(luma), static_cast<double>(tuning.weightExponent)) * sampleArea;
        for (int i = 0; i < 3; ++i) stats.weighted[i] += w * rgb[i];
        stats.weight += w;
        if (luma > tuning.litThreshold) stats.litArea += sampleArea;
    }
}

} // namespace

Mesh ExtractEmissiveMesh(const Mesh& mesh, const std::vector<bool>& candidateMaterials) {
    constexpr std::uint32_t kUnused = ~0u;
    Mesh out;
    out.materials = mesh.materials;
    std::vector<std::uint32_t> remap(mesh.vertices.size(), kUnused);
    for (const SubMesh* sub : CandidateSubmeshes(mesh, candidateMaterials)) {
        SubMesh copy = *sub;
        copy.indexOffset = static_cast<std::uint32_t>(out.indices.size());
        for (std::uint32_t k = 0; k < sub->indexCount; ++k) {
            const std::uint32_t source = mesh.indices[sub->indexOffset + k];
            if (source >= mesh.vertices.size()) {
                out.indices.push_back(kUnused); // 範囲外のまま渡し、三角形の収集で同じように飛ばす
                continue;
            }
            if (remap[source] == kUnused) {
                remap[source] = static_cast<std::uint32_t>(out.vertices.size());
                out.vertices.push_back(mesh.vertices[source]);
            }
            out.indices.push_back(remap[source]);
        }
        out.submeshes.push_back(copy);
    }
    return out;
}

std::vector<EmissiveCluster> BuildEmissiveClusters(const Mesh& mesh, const std::vector<bool>& candidateMaterials,
                                                   const EmissiveImageLookup& lookupImage,
                                                   const EmissiveClusterTuning& tuning) {
    std::vector<EmissiveCluster> clusters;
    const std::vector<Triangle> triangles = CollectTriangles(mesh, candidateMaterials);
    if (triangles.empty()) return clusters;
    const std::vector<std::vector<std::size_t>> groups =
        SplitLargeGroups(triangles, ConnectTriangles(mesh, triangles), tuning.maxClusterSize);

    std::unordered_map<std::uint32_t, std::optional<EmissiveImageView>> imageOfMaterial;
    for (const std::vector<std::size_t>& group : groups) {
        const Triangle& first = triangles[group.front()];
        EmissiveCluster cluster;
        cluster.partIndex = first.partIndex;
        cluster.materialIndex = first.materialIndex;
        double center[3] = {0.0, 0.0, 0.0}, normal[3] = {0.0, 0.0, 0.0}, area = 0.0;
        for (const std::size_t t : group) {
            for (int i = 0; i < 3; ++i) {
                center[i] += triangles[t].centroid[i] * triangles[t].area;
                normal[i] += triangles[t].normal[i];
            }
            area += triangles[t].area;
        }
        // 法線の合計(外積の和)の長さは、面の向きへ射影した面積の2倍。
        const double normalLength = std::sqrt(Dot3(normal, normal));
        const double projectedArea = 0.5 * normalLength;
        if (projectedArea < kMinProjectedRatio * area) continue;
        for (int i = 0; i < 3; ++i) {
            center[i] /= area;
            normal[i] /= normalLength;
            cluster.center[i] = static_cast<float>(center[i]);
            cluster.normal[i] = static_cast<float>(normal[i]);
        }
        cluster.area = static_cast<float>(projectedArea);
        FitRectangle(mesh, triangles, group, center, normal, projectedArea, cluster.halfU, cluster.halfV);

        auto found = imageOfMaterial.find(cluster.materialIndex);
        if (found == imageOfMaterial.end()) {
            std::optional<EmissiveImageView> image;
            const std::string& path = mesh.materials[cluster.materialIndex].texturePath;
            if (!path.empty() && lookupImage) image = lookupImage(path);
            if (image && (image->width == 0 || image->height == 0 || image->rgba == nullptr)) image.reset();
            found = imageOfMaterial.emplace(cluster.materialIndex, image).first;
        }
        if (found->second) {
            ColorStats stats;
            for (const std::size_t t : group) AccumulateTriangleColor(mesh, triangles[t], *found->second, tuning, stats);
            if (stats.weight <= 0.0) continue;  // 真っ黒なテクスチャの面は光らない
            for (int i = 0; i < 3; ++i) cluster.color[i] = static_cast<float>(stats.weighted[i] / stats.weight);
            cluster.litFraction = static_cast<float>(stats.litArea / area);
        }
        clusters.push_back(cluster);
    }
    return clusters;
}

} // namespace rs::render
