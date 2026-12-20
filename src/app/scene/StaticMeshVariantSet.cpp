//
// StaticMeshVariantSet.cpp
//
#include "StaticMeshVariantSet.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../../plugins/load/PluginLoader.h"
#include "../../plugins/load/PluginRenderDefinition.h"

namespace rs::app {

void StaticVariantDraw::SetBoundRadius(const float aabbMin[3], const float aabbMax[3]) {
    float cornerSquared = 0.0f;
    for (int axis = 0; axis < 3; ++axis) {
        const float extent = std::max(std::abs(aabbMin[axis]), std::abs(aabbMax[axis]));
        cornerSquared += extent * extent;
    }
    float partOffset = 0.0f;
    for (const rs::core::Mat4& world : partWorlds)
        partOffset = std::max(partOffset, std::sqrt(world.m[12] * world.m[12] + world.m[13] * world.m[13] + world.m[14] * world.m[14]));
    boundRadius = std::sqrt(cornerSquared) + partOffset;
}

size_t BandIndexOfStart(const std::vector<int32_t>& bandStarts, int32_t bandStart) {
    if (bandStarts.empty()) return 0;
    // 開始値がbandStart以下の最後のバンド。
    std::vector<int32_t>::const_iterator it =
        std::upper_bound(bandStarts.begin(), bandStarts.end(), bandStart);
    return it == bandStarts.begin() ? 0 : static_cast<size_t>(it - bandStarts.begin()) - 1;
}

bool StaticMeshVariantSet::HasAnyHeadlight() const {
    for (const std::shared_ptr<const std::vector<StaticHeadlight>>& lights : headlightsOfVariant) {
        if (lights != nullptr) return true;
    }
    return false;
}

bool StaticMeshVariantSet::HasAnyLocalLight() const {
    if (HasAnyHeadlight()) return true;
    for (const std::shared_ptr<const EmissiveSourceSet>& sources : emissiveOfVariant) {
        if (sources != nullptr) return true;
    }
    return false;
}

size_t StaticMeshVariantSet::VariantIndex(size_t stateSlot, int32_t bandStart) const {
    const size_t band = BandIndexOfStart(bandStarts, bandStart);
    const size_t index = stateSlot * BandCount() + band;
    return index < variantOfBand.size() ? variantOfBand[index] : 0;
}

bool StaticMeshVariantSet::AllVariantsEmpty() const {
    return !FirstDrawnVariant().has_value();
}

std::optional<size_t> StaticMeshVariantSet::FirstDrawnVariant() const {
    for (size_t i = 0; i < VariantCount(); ++i) {
        if (!VariantEmpty(i)) return i;
    }
    return std::nullopt;
}

rs::render::Mesh StaticMeshVariantSet::BuildVariantMesh(size_t i) const {
    if (i >= VariantCount() || VariantEmpty(i)) return {};
    if (!DrawsByDefinition()) return i < variants.size() ? variants[i] : rs::render::Mesh{};
    const StaticVariantDraw& draw = *drawOfVariant[i];
    return rs::legacy_plugin::BuildRowMesh(*definition, draw.row, draw.partWorlds);
}

namespace {

bool BitsEqual(const float* a, const float* b, size_t count) {
    return std::memcmp(a, b, sizeof(float) * count) == 0;
}

bool MaterialsIdentical(const rs::render::Material& a, const rs::render::Material& b) {
    // Material::operator==(全フィールド)に加え、浮動小数はビット列でも一致させる。
    return a == b && BitsEqual(a.diffuse, b.diffuse, 4) && BitsEqual(a.ambient, b.ambient, 3) &&
           BitsEqual(a.specular, b.specular, 3) && BitsEqual(a.emissive, b.emissive, 3) &&
           BitsEqual(&a.power, &b.power, 1) && BitsEqual(a.uvTransform, b.uvTransform, 6);
}

bool VerticesIdentical(const rs::render::MeshVertex& a, const rs::render::MeshVertex& b) {
    return BitsEqual(a.pos, b.pos, 3) && BitsEqual(a.normal, b.normal, 3) &&
           BitsEqual(a.uv, b.uv, 2) && a.partIndex == b.partIndex &&
           std::equal(std::begin(a.color), std::end(a.color), std::begin(b.color));
}

bool SubMeshesIdentical(const rs::render::SubMesh& a, const rs::render::SubMesh& b) {
    return a.materialIndex == b.materialIndex && a.indexOffset == b.indexOffset &&
           a.indexCount == b.indexCount && a.alphaClass == b.alphaClass &&
           a.alphaTestClip == b.alphaTestClip && a.alphaSplit == b.alphaSplit &&
           a.vertexAlpha == b.vertexAlpha && BitsEqual(a.center, b.center, 3);
}

} // namespace

bool MeshesIdentical(const rs::render::Mesh& a, const rs::render::Mesh& b) {
    return a.vertices.size() == b.vertices.size() && a.indices.size() == b.indices.size() &&
           a.submeshes.size() == b.submeshes.size() && a.materials.size() == b.materials.size() &&
           a.indices == b.indices &&
           std::equal(a.vertices.begin(), a.vertices.end(), b.vertices.begin(), VerticesIdentical) &&
           std::equal(a.submeshes.begin(), a.submeshes.end(), b.submeshes.begin(),
                      SubMeshesIdentical) &&
           std::equal(a.materials.begin(), a.materials.end(), b.materials.begin(),
                      MaterialsIdentical);
}

bool StaticVariantDraw::DrawsSameAs(const StaticVariantDraw& other) const {
    if (row.parts.size() != other.row.parts.size()) return false;
    for (size_t i = 0; i < row.parts.size(); ++i) {
        const rs::legacy_plugin::PluginRenderRow::Part& a = row.parts[i];
        const rs::legacy_plugin::PluginRenderRow::Part& b = other.row.parts[i];
        if (a.partDefIndex != b.partDefIndex || a.candidateLayoutIndex != b.candidateLayoutIndex ||
            a.materials.size() != b.materials.size())
            return false;
        if (!std::equal(a.materials.begin(), a.materials.end(), b.materials.begin(), MaterialsIdentical)) return false;
        // 描くパーツの姿勢だけを比べる(非表示のパーツの姿勢は見た目に関わらない)。
        const size_t pose = static_cast<size_t>(a.partDefIndex);
        if (pose >= partWorlds.size() || pose >= other.partWorlds.size()) return false;
        if (std::memcmp(partWorlds[pose].m, other.partWorlds[pose].m, sizeof(partWorlds[pose].m)) != 0) return false;
    }
    return true;
}

} // namespace rs::app
