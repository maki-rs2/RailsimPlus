//
// AlignmentDVec3.h - 線形の生成とサンプルが共通に使う double ベクトルの変換と基本演算。
//
// 長い線路では区間ごとの float の丸めが積み上がるので、姿勢を持ち回る計算は double で行い、
// float にするのは出力する境界だけにする。
//
#pragma once

#include <cmath>

#include "../../core/Epsilon.h"
#include "../../core/Math.h"

namespace rs::world {

inline rs::core::DVec3 ToD3(const rs::core::Vec3& v) { return {v.x, v.y, v.z}; }
inline rs::core::Vec3 ToVec3(const rs::core::DVec3& v) {
    return rs::core::Vec3(static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z));
}
inline rs::core::DVec3 operator+(const rs::core::DVec3& a, const rs::core::DVec3& b) {
    return rs::core::Add(a, b);
}
inline rs::core::DVec3 operator-(const rs::core::DVec3& a, const rs::core::DVec3& b) {
    return rs::core::Sub(a, b);
}
inline rs::core::DVec3 operator-(const rs::core::DVec3& a) { return {-a.x, -a.y, -a.z}; }
inline rs::core::DVec3 operator*(const rs::core::DVec3& a, double s) { return rs::core::Scale(a, s); }

// 長さが極小のときは零ベクトルを返す(しきい値は Vec3::Normalized と同じ)。
inline rs::core::DVec3 NormalizedD(const rs::core::DVec3& v) {
    const double l = rs::core::Length(v);
    return l > rs::core::kNormalizeLengthEps ? v * (1.0 / l) : rs::core::DVec3{};
}

// ComputeRightVector の double 版。
inline rs::core::DVec3 ComputeRightVectorD(const rs::core::DVec3& dir, const rs::core::DVec3& up) {
    using rs::core::DVec3;
    DVec3 right = NormalizedD(rs::core::Cross(up, dir));
    if (rs::core::Length(right) < rs::core::kDegenerateVectorEps) {
        right = NormalizedD(rs::core::Cross(DVec3{0.0, 1.0, 0.0}, dir));
        if (rs::core::Length(right) < rs::core::kDegenerateVectorEps) right = DVec3{1.0, 0.0, 0.0};
    }
    return right;
}

// RotateAroundAxis の double 版(ロドリゲスの回転公式)。
inline rs::core::DVec3 RotateAroundAxisD(const rs::core::DVec3& v, const rs::core::DVec3& axis,
                                         double angleRad) {
    const double c = std::cos(angleRad);
    const double s = std::sin(angleRad);
    return v * c + rs::core::Cross(axis, v) * s + axis * (rs::core::Dot(axis, v) * (1.0 - c));
}

} // namespace rs::world
