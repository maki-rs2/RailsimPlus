#include "TrackingMoveSolve.h"

#include <cmath>
#include <limits>

namespace rs::legacy_plugin {

using namespace rs::core;

namespace {

DVec3 ClosestOnTrackingLine(const DVec3& start, const DVec3& d, const DVec3& origin, const DVec3& u) {
    const DVec3 offset = Sub(start, origin);
    const double b = Dot(u, d);
    return Add(start, Scale(d, (Dot(d, offset) - b * Dot(u, offset)) / (b * b - 1.0)));
}

} // namespace

TrackingMoveResult SolveTrackingMove(const TrackingWorldMatrix& world,
    const rs::legacy_pi::TrackingMoveCustomizer& move, const std::vector<TrackingSegment>& segments) {
    TrackingMoveResult result{false, {move.displacement[0], move.displacement[1], move.displacement[2]}};
    const DVec3 x{world[0], world[1], world[2]};
    const DVec3 y{world[4], world[5], world[6]};
    const DVec3 z{world[8], world[9], world[10]};
    const DVec3 t{world[12], world[13], world[14]};
    const double width = move.sliderHalfRange > 0.0f ? move.sliderHalfRange : move.ascentRange;
    const DVec3 a = Add(t, Scale(x, width));
    const DVec3 b = Sub(t, Scale(x, width));
    const DVec3 p = Add(t, Add(Scale(x, move.displacement[0]),
                              Add(Scale(y, move.displacement[1]), Scale(z, move.displacement[2]))));
    const DVec3 ab = Sub(a, b);
    const double abSquared = Dot(ab, ab);
    const DVec3 normal = Normalize(Cross(ab, Sub(a, p)));
    if (abSquared == 0.0 || Dot(normal, normal) == 0.0) return result;
    // RailSim II の初期距離と XMPlaneIntersectLine の平行判定に合わせる。
    double minHeight = 100.0;
    constexpr double kPlaneParallelEps = std::numeric_limits<float>::epsilon();
    for (const TrackingSegment& segment : segments) {
        const DVec3 reverse = Sub(segment.start, segment.end);
        const double denominator = Dot(normal, reverse);
        if (std::abs(denominator) <= kPlaneParallelEps) continue;
        const DVec3 intersection = Add(segment.start,
            Scale(reverse, Dot(normal, Sub(a, segment.start)) / denominator));
        if (Dot(Sub(intersection, segment.start), Sub(intersection, segment.end)) > 0.0) continue;
        const DVec3 foot = Add(b, Scale(ab, Dot(Sub(intersection, b), ab) / abSquared));
        const double height = Length(Sub(intersection, foot));
        const bool inRange = move.sliderHalfRange > 0.0f
            ? Dot(Sub(foot, a), Sub(foot, b)) < 0.0 && height <= move.ascentRange
            : Length(Sub(intersection, t)) <= move.ascentRange;
        if (!inRange || height >= minHeight) continue;
        minHeight = height;
        const DVec3 offset = Sub(intersection, t);
        result = {true, {move.sliderHalfRange > 0.0f ? 0.0 : Dot(offset, x),
                         Dot(offset, y), Dot(offset, z)}};
    }
    return result;
}

TrackingRotationResult SolveTrackingRotation(const TrackingWorldMatrix& world,
    const rs::legacy_pi::TrackingRotationCustomizer& rotation, const std::vector<TrackingSegment>& segments) {
    TrackingRotationResult result{false, rotation.rotationAngleRad, {}};
    const DVec3 x{world[0], world[1], world[2]};
    const DVec3 y{world[4], world[5], world[6]};
    const DVec3 z{world[8], world[9], world[10]};
    const DVec3 t{world[12], world[13], world[14]};
    const DVec3 axis = Add(Scale(x, rotation.rotationAxis[0]),
        Add(Scale(y, rotation.rotationAxis[1]), Scale(z, rotation.rotationAxis[2])));
    const DVec3 u = Scale(Normalize(axis), -1.0);
    const DVec3 a = Add(t, Scale(axis, rotation.sliderHalfRange));
    const DVec3 b = Sub(t, Scale(axis, rotation.sliderHalfRange));
    const DVec3 ab = Sub(a, b);
    const double abSquared = Dot(ab, ab);
    const DVec3 normal = Normalize(Cross(y, axis));
    const double radius = rotation.rotationRadius;
    // RailSim II の候補順位は、半径上の交点までの距離 k の降順。
    double maxK = 0.0;
    for (const TrackingSegment& segment : segments) {
        DVec3 d = Normalize(Sub(segment.end, segment.start));
        DVec3 point, foot, q, r;
        double height = 0.0;
        if (rotation.sliderHalfRange >= 0.0f) {
            // 軸と線分が平行なときは、前の線分の計算結果を使い回さず採用しない。
            constexpr double kAxisParallelEps = 1e-5; // 正規化した方向の外積で判定する平行の閾値。
            if (abSquared == 0.0 || Length(Cross(u, d)) < kAxisParallelEps) continue;
            const double dot = Dot(u, d);
            const double denominator = 1.0 - dot * dot;
            const DVec3 offset = Sub(segment.start, t);
            q = ClosestOnTrackingLine(segment.start, d, t, u);
            r = Add(t, Scale(u, (Dot(u, offset) - dot * Dot(d, offset)) / denominator));
            height = Length(Sub(q, r));
        } else {
            // RailSim II と同じく、線分方向ではなく原点から終点への方向へ射影する。
            const DVec3 e = Normalize(Sub(segment.end, t));
            foot = Add(t, Scale(e, Dot(Sub(segment.start, t), e)));
            height = Length(Sub(segment.start, foot));
        }
        if (height > radius) continue;
        const double k = std::sqrt(radius * radius - height * height);
        if (k <= maxK) continue;
        if (rotation.sliderHalfRange >= 0.0f) {
            const DVec3 m = Normalize(Cross(Scale(axis, -1.0), Sub(q, r)));
            point = ClosestOnTrackingLine(segment.start, d, Add(q, Scale(m, k)), u);
            foot = Add(b, Scale(ab, Dot(Sub(point, b), ab) / abSquared));
            if (Dot(Sub(foot, a), Sub(foot, b)) >= 0.0) continue;
        } else {
            if (Dot(z, d) < 0.0) d = Scale(d, -1.0);
            point = Add(foot, Scale(d, k));
        }
        if (Dot(Sub(point, segment.start), Sub(point, segment.end)) >= 0.0) continue;
        maxK = k;
        result.found = true;
        if (rotation.sliderHalfRange >= 0.0f)
            result.angleRad = std::acos(std::clamp(Dot(Normalize(Sub(point, foot)), normal), -1.0, 1.0));
        else result.direction = Normalize(Sub(point, t));
    }
    return result;
}

Mat4 ComposeTrackingDirection(const TrackingWorldMatrix& world, const DVec3& direction, double ratio) {
    const DVec3 x{world[0], world[1], world[2]};
    const DVec3 y{world[4], world[5], world[6]};
    const DVec3 z{world[8], world[9], world[10]};
    const DVec3 newZ = Normalize(Add(z, Scale(Sub(direction, z), ratio)));
    const DVec3 newX = Normalize(Cross(y, newZ));
    const DVec3 newY = Normalize(Cross(newZ, newX));
    // 位置を含む逆行列を掛けず、基底だけを戻すので、大きなワールド座標でも位置がずれない。
    const DVec3 dualX = Cross(y, z), dualY = Cross(z, x), dualZ = Cross(x, y);
    const double determinant = Dot(x, dualX);
    Mat4 delta = Mat4::Identity();
    if (determinant == 0.0) return delta;
    const DVec3 rows[] = {Scale(newX, Length(x)), Scale(newY, Length(y)), Scale(newZ, Length(z))};
    for (size_t row = 0; row < 3; ++row) {
        delta.m[row * 4] = static_cast<float>(Dot(rows[row], dualX) / determinant);
        delta.m[row * 4 + 1] = static_cast<float>(Dot(rows[row], dualY) / determinant);
        delta.m[row * 4 + 2] = static_cast<float>(Dot(rows[row], dualZ) / determinant);
    }
    return delta;
}

TrackingWorldMatrix ComposeTrackingWorld(const Mat4& local, const Mat4& base,
                                         const Mat4& placementToWorld) {
    TrackingWorldMatrix intermediate{}, world{};
    for (size_t row = 0; row < 4; ++row)
        for (size_t col = 0; col < 4; ++col)
            for (size_t k = 0; k < 4; ++k)
                intermediate[row * 4 + col] += static_cast<double>(local.m[row * 4 + k]) * base.m[k * 4 + col];
    for (size_t row = 0; row < 4; ++row)
        for (size_t col = 0; col < 4; ++col)
            for (size_t k = 0; k < 4; ++k)
                world[row * 4 + col] += intermediate[row * 4 + k] * placementToWorld.m[k * 4 + col];
    return world;
}

} // namespace rs::legacy_plugin
