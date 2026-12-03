//
// MeshLocalLightShader.h - ローカルライト(灯具・自己発光の面がまわりの面を照らす光)の HLSL
//
// 光源の読み出しと格子の引き方、円錐の点の光源の式は LocalLightGridShader.h(霧と共用)。
// kMeshLocalLightShader は長方形の光源の計算で、kLocalLightGridShader と MeshBrdfShader.h の後ろ・MeshShadeSurfaceShader.h の前に連結する。
// kMeshLocalLightShadeShader は材質の式(DirectDiffuse・DirectSpecular)を使う1件分の明るさで、
// kMeshShadeSurfaceShader と kMeshShadeSurfaceMainShader の間に連結し、ShadeSurface が光源ごとに呼ぶ。
//
// 光の形は2つ。
// - 円錐の点の光源(灯具): 距離の2乗で弱め、円錐の外で0にする。
// - 片面だけが光る長方形(自己発光の面): 拡散は長方形の照度を辺ごとの積分で求め、面の裏へ回る分(地平線)は
//   同じ形態係数の球に置き換えて切る。鏡面は、反射の向きにいちばん近い長方形の上の点を点の光源とみなし、
//   光源の大きさで分布が広がる分のエネルギーを補正する。
//
#pragma once

namespace rs::render {

inline constexpr const char* kMeshLocalLightShader = R"HLSL(
// cbuffer Constants の gLocalLights・gLocalLightGrid から、格子の引き方を組み立てる。
LocalLightGridParams MeshLocalLightGrid() {
    LocalLightGridParams grid;
    grid.srv = gLocalLights.y == 0u ? 0u : gLocalLights.x;
    grid.cellsOffset = gLocalLights.z;
    grid.indicesOffset = gLocalLights.w;
    grid.side = uint(gLocalLightGrid.w);
    grid.origin = gLocalLightGrid.xy;
    grid.cellSize = gLocalLightGrid.z;
    return grid;
}

// 球に置き換えるときの形態係数の上限(1にすると球の見かけの大きさの式が割り算で発散する)。
static const float kRectMaxFormFactor = 0.9999;

// 多角形の辺1本(a→b。どちらも受け側の点から頂点への単位ベクトル)の積分。全部の辺で足すと、
// 法線へ射影する前の形態係数のベクトルになる(長さが、その向きの面から見た形態係数)。
// θ/(2π sinθ) は有理式で近似する(acos のままだと、明るい光と滑らかな面で精度が足りずに縞が出る)。
float3 PolygonEdgeFormFactor(float3 a, float3 b) {
    float x = dot(a, b);
    float y = abs(x);
    float p = 0.8543985 + (0.4965155 + 0.0145206 * y) * y;
    float q = 3.4175940 + (4.1616724 + y) * y;
    float v = p / q;
    float thetaOverSin = x > 0.0 ? v : 0.5 * rsqrt(max(1.0 - x * x, 1e-7)) - v;
    return cross(a, b) * thetaOverSin;
}

// 面の裏へ一部が回った球の照度(輝度1あたり。π を含む)。cosTheta は受け側の法線と球の中心の向きの余弦、
// sinSigmaSqr は球の見かけの半角の sin² (= 形態係数)。球が全部表側にあれば π × sinSigmaSqr × cosTheta。
float HorizonClippedSphereIlluminance(float cosTheta, float sinSigmaSqr) {
    if (cosTheta * cosTheta > sinSigmaSqr) return kPi * sinSigmaSqr * saturate(cosTheta);
    float sinTheta = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));
    float x = sqrt(1.0 / sinSigmaSqr - 1.0);
    float y = clamp(-x * cosTheta / max(sinTheta, 1e-6), -1.0, 1.0);
    float sinThetaSqrtY = sinTheta * sqrt(1.0 - y * y);
    return max((cosTheta * acos(y) - x * sinThetaSqrtY) * sinSigmaSqr + atan(sinThetaSqrtY / x), 0.0);
}

// 長方形の上で、p を面に沿って動かしたときにいちばん近い点。
float3 ClampToRectangle(LocalLightData l, float3 p, float3 uDir, float uLength, float3 vDir, float vLength) {
    float3 offset = p - l.position;
    return l.position + uDir * clamp(dot(offset, uDir), -uLength, uLength) +
           vDir * clamp(dot(offset, vDir), -vLength, vLength);
}

// 長方形の光源の、拡散と鏡面それぞれの向きと明るさ。
struct RectLightTerms {
    float3 diffuseDir;     // 照度のベクトルの向き
    float3 diffuseColor;   // 照度(受け側の面の向きを含む。DirectDiffuse の ndl は1にして掛ける)
    float3 specularDir;    // 代表点への向き
    float3 specularColor;  // 代表点を点の光源とみなした 強さ ÷ 距離²
    float sourceRadius;    // 長方形と同じ面積の円の半径(鏡面の補正に使う)
    float specularDistance;
};

// n は受け側の法線、v は受け側の点からカメラへの単位ベクトル。届く距離の外では明るさ0を返す。
// 面の裏側の画素は LoadLocalLightReaching が先に外すので、ここへは来ない。
RectLightTerms RectLightAt(LocalLightData l, float3 wpos, float3 n, float3 v) {
    RectLightTerms t;
    t.diffuseDir = n;
    t.diffuseColor = float3(0.0, 0.0, 0.0);
    t.specularDir = n;
    t.specularColor = float3(0.0, 0.0, 0.0);
    t.sourceRadius = 0.0;
    t.specularDistance = 1.0;
    float front = dot(wpos - l.position, l.direction);
    float uLength = l.uLength;
    float vLength = l.vLength;
    float3 uDir = l.halfU / max(uLength, 1e-8);
    float3 vDir = l.halfV / max(vLength, 1e-8);
    float3 closest = ClampToRectangle(l, wpos, uDir, uLength, vDir, vLength);
    float3 toClosest = closest - wpos;
    float window = LocalLightWindow(dot(toClosest, toClosest), l.range);
    if (window <= 0.0) return t;

    // 拡散: 4辺の積分で形態係数のベクトルを求め、光の側へ向ける(頂点の回り方で符号が変わる)。
    float3 c0 = normalize(l.position - l.halfU - l.halfV - wpos);
    float3 c1 = normalize(l.position + l.halfU - l.halfV - wpos);
    float3 c2 = normalize(l.position + l.halfU + l.halfV - wpos);
    float3 c3 = normalize(l.position - l.halfU + l.halfV - wpos);
    float3 f = PolygonEdgeFormFactor(c0, c1) + PolygonEdgeFormFactor(c1, c2) + PolygonEdgeFormFactor(c2, c3) +
               PolygonEdgeFormFactor(c3, c0);
    if (dot(f, l.direction) > 0.0) f = -f;
    float formFactor = length(f);
    if (formFactor > 1e-8) {
        t.diffuseDir = f / formFactor;
        float illuminance = HorizonClippedSphereIlluminance(dot(n, t.diffuseDir), min(formFactor, kRectMaxFormFactor));
        // 直射光の式は「光の色 = 照度 ÷ π」で受け取る(DirectDiffuse は 1/π を掛けない)。
        t.diffuseColor = l.color * (illuminance / kPi * window);
    }

    // 鏡面: 反射の向きが面の平面と交わる点を長方形の中に収めた点(代表点)。面の側へ向かわない反射は、
    // 受け側の点にいちばん近い長方形の上の点を使う。
    float3 r = reflect(-v, n);
    float toward = dot(r, l.direction);
    float3 representative = closest;
    if (toward < -1e-4) {
        float3 hit = wpos + r * (front / -toward);
        representative = ClampToRectangle(l, hit, uDir, uLength, vDir, vLength);
    }
    float3 toRepresentative = representative - wpos;
    float distanceSq = max(dot(toRepresentative, toRepresentative), 1e-8);
    t.specularDir = toRepresentative * rsqrt(distanceSq);
    float area = l.area;
    float cosEmit = saturate(dot(l.direction, -t.specularDir));
    // 距離² に 面積/π を足して、面のすぐそばで発散しないようにする。
    t.specularColor = l.color * (area * cosEmit / (kPi * (distanceSq + area / kPi)) * window);
    t.sourceRadius = l.sourceRadius;
    t.specularDistance = sqrt(distanceSq);
    return t;
}

// 代表点で照らすと、鏡面の分布が光源の見かけの大きさだけ広がり、エネルギーが増える。広げた分布の正規化の比で戻す
// (球の光源の近似。GGX の分布にだけ使う)。roughness は知覚の粗さ(GGX の α はその2乗)。
// 比の基準は、直射光の鏡面(DirectSpecularGgx)が分布に使う α(太陽の円盤で広げた値)にそろえる。
float RectSpecularNormalization(float roughness, float sourceRadius, float distance) {
    float alpha = SunDiskWidenedAlpha(roughness * roughness);
    float widened = saturate(alpha + sourceRadius / (3.0 * max(distance, 1e-4)));
    float ratio = alpha / max(widened, 1e-4);
    return ratio * ratio;
}
)HLSL";

inline constexpr const char* kMeshLocalLightShadeShader = R"HLSL(
// ローカルライト1件の直射光(影なし)。v は受け側の点からカメラへの単位ベクトル。
DirectLighting EvaluateLocalLight(LocalLightData l, float3 n, float3 wpos, float3 v, SurfaceMaterial m, float3 albedo,
                                  float3 specColor, float specPower) {
    DirectLighting result;
    result.diffuse = float3(0.0, 0.0, 0.0);
    result.specular = float3(0.0, 0.0, 0.0);
    if (IsRectangleLight(l.cosOuter)) {
        RectLightTerms rect = RectLightAt(l, wpos, n, v);
        if (all(rect.diffuseColor <= 0.0) && all(rect.specularColor <= 0.0)) return result;
        SurfaceView diffuseView = MakeSurfaceViewToCamera(n, v, rect.diffuseDir);
        diffuseView.ndl = 1.0;  // 照度に受け側の面の向きが入っている
        result.diffuse = DirectDiffuse(diffuseView, m, albedo, 1.0) * rect.diffuseColor;
        // Blinn-Phong(レガシー)は正規化した分布を持たないので補正しない。
        float specularScale =
            m.blinnPhong ? 1.0 : RectSpecularNormalization(m.directRoughness, rect.sourceRadius, rect.specularDistance);
        result.specular = DirectSpecular(MakeSurfaceViewToCamera(n, v, rect.specularDir), m, specColor, specPower, 1.0) *
                          rect.specularColor * specularScale;
        return result;
    }
    float3 toLight;
    float3 lightColor;
    SpotLightAt(l, wpos, toLight, lightColor);
    if (all(lightColor <= 0.0)) return result;
    return EvaluateDirectLightingToCamera(n, v, toLight, m, albedo, specColor, specPower, 1.0, lightColor);
}

// ローカルライト1件の拡散と鏡面へ、画面空間の遮蔽を掛ける。掛けるのは次のすべてを満たすときだけ(重さは 画素 × 光源 × 歩数)。
// 受け側の点から光源までが gLocalLightOcclusionParams.x 以内、マスの番号の一覧の先頭から上限の件数以内、
// 照らし返しが0でない。満たさない光源は何もしない。
// origin は MakeLocalLightOcclusionOrigin(wpos, 頂点法線) の値。
void OccludeLocalLight(inout DirectLighting local, LocalLightData light, uint listIndex, float3 wpos,
                       LocalLightOcclusionOrigin origin, float noise) {
    [branch] if (!LocalLightOcclusionActive() || listIndex >= LocalLightOcclusionMaxLights()) return;
    float3 offset = light.position - wpos;
    [branch] if (dot(offset, offset) > gLocalLightOcclusionParams.x * gLocalLightOcclusionParams.x) return;
    [branch] if (all(local.diffuse <= 0.0) && all(local.specular <= 0.0)) return;
    float visibility = LocalLightVisibility(origin, light.position, noise);
    local.diffuse *= visibility;
    local.specular *= visibility;
}
)HLSL";

} // namespace rs::render
