#include "MeshPipeline.h"
#include "../../platform/EnvironmentVariable.h"
#include "SubmeshAlphaClassify.h"
#include <spdlog/spdlog.h>

namespace rs::render {

void MeshPipeline::ClassifySubmeshTransparency(const Mesh& mesh) {
    const bool kDumpClass = rs::platform::ReadEnvironmentVariable("RS_DUMP_ALPHA_CLASS") != nullptr;
    const bool kBuildMode = AlphaZeroKBuildEnabled();
    std::vector<SubMesh> semiParts;
    std::vector<SubMesh> classified;
    for (SubMesh& sm : geometry_.Submeshes()) {
        const Material* material = materialSet_.MaterialAt(sm.materialIndex);
        const GpuTexture* texture = materialSet_.TextureAt(sm.materialIndex);
        const TextureAlphaStats stats = TextureAlphaAt(sm.materialIndex);
        classified.clear();
        AppendClassifiedSubmesh(sm, material, stats, kBuildMode, classified);
        sm = classified.front();
        // 分割した半透明側は全サブメッシュの後ろに足し、同じアルファの順序を保つ。
        if (classified.size() == 2) semiParts.push_back(classified.back());
        if (kDumpClass && material) {
            const Material& mm = *material;
            const bool legacyOpaqueHasAlphaTex =
                !sm.IsLateOpaque() && !sm.IsTransparent() && stats.valid && texture->hasAlpha;
            spdlog::info("[alphaclass] mat={} diffuseA={:.3f} matAlpha={} texHole={} "
                         "hasAlpha={} swappable={} forceCut={} alphaOverride={} "
                         "-> transparent={} cutout={} lateOpaque={} opaqueHasAlphaTex={} "
                         "tex='{}' class={}",
                         sm.materialIndex, mm.diffuse[3], (material->diffuse[3] < 1.0f), stats.hasZeroAlpha,
                         stats.valid && texture->hasAlpha, material->swappableTexture,
                         AlphaZeroForcesCut(material->forceAlphaTest, kBuildMode), material->hasAlphaOverride,
                         sm.IsTransparent(), sm.alphaTestClip && !sm.IsTransparent(), sm.IsLateOpaque(),
                         legacyOpaqueHasAlphaTex, mm.texturePath, SubmeshAlphaClassName(sm.alphaClass));
        }
    }
    geometry_.Submeshes().insert(geometry_.Submeshes().end(), semiParts.begin(), semiParts.end());
    SortSubmeshesByMaterialAlpha(geometry_.Submeshes(),
        [&mesh](uint32_t index) { return mesh.SortAlphaAt(index); });
}

TextureAlphaStats MeshPipeline::TextureAlphaAt(uint32_t materialIndex) const {
    const GpuTexture* texture = materialSet_.TextureAt(materialIndex);
    return texture ? TextureAlphaStats{texture->valid, texture->hasZeroAlpha, texture->hasAlpha,
                                      texture->semiAlphaFraction} : TextureAlphaStats{};
}

} // namespace rs::render
