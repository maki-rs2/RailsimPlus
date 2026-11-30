//
// DepthReconstruct.h - Reversed-Z の深度(0〜1)を視空間の奥行きへ戻す係数
//
// 本編の射影行列(PerspectiveLH、近=1・遠=0)の逆。視空間の z = b / (d - a)。
// シェーダ側の同じ式は DepthReconstructShader.h。AO とローカルライトの遮蔽が共有する。
//
#pragma once

namespace rs::render {

struct DepthLinearization {
    float a = 0.0f;
    float b = 0.0f;
};

constexpr DepthLinearization MakeDepthLinearization(float nearZ, float farZ) {
    return {nearZ / (nearZ - farZ), nearZ * farZ / (farZ - nearZ)};
}

constexpr float ViewZFromDepth(float depth, DepthLinearization linearization) {
    return linearization.b / (depth - linearization.a);
}

} // namespace rs::render
