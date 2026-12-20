//
// StaticDefinitionRows.cpp
//
#include "StaticDefinitionRows.h"

#include <unordered_map>

#include <spdlog/spdlog.h>

#include "../../render/resource/TextureManager.h"
#include "TrainRowDrawing.h"

namespace rs::app {

namespace {

void ClearTextures(rs::render::Material& material) {
    material.texturePath.clear();
    material.normalPath.clear();
    material.ormPath.clear();
}

// 行の材質のうち、番号 index のもの。行の部品が持たない材質は、定義の元の材質。
const rs::render::Material& RowMaterialOrBase(const rs::legacy_plugin::PluginRenderDefinition& definition,
                                              const rs::legacy_plugin::PluginRenderRow& row, size_t index) {
    for (const rs::legacy_plugin::PluginRenderRow::Part& part : row.parts) {
        if (index >= part.materialFirst && index - part.materialFirst < part.materials.size())
            return part.materials[index - part.materialFirst];
    }
    return definition.mesh.materials[index];
}

} // namespace

bool BuildStaticRowResources(ID3D12Device* device, DirectX::ResourceUploadBatch& upload,
                             rs::render::TrainInstanceBatch& batch,
                             const rs::legacy_plugin::PluginRenderDefinition& definition,
                             const StaticVariantDraw& draw, StaticRowResources& out) {
    out = {};
    out.generation = batch.Generation();
    // 枠が足りない材質は画像なしにして描くので、行の写しで扱う。
    rs::legacy_plugin::PluginRenderRow row = draw.row;
    const std::vector<uint32_t>& dynamicIndices = definition.dynamicMaterialIndices;
    const auto dynamicSlot = [&dynamicIndices](uint32_t index) {
        return static_cast<size_t>(std::find(dynamicIndices.begin(), dynamicIndices.end(), index) - dynamicIndices.begin());
    };

    // 1) 描く材質の画像を張る。動的材質は行の値が張る先を引くので読み込むだけ、動的でない材質は材質へ直接張る。
    ForEachDrawnRowMaterial(definition, row, [&](uint32_t index, rs::render::Material& material) {
        if (material.texturePath.empty()) return;
        const bool dynamic = dynamicSlot(index) < dynamicIndices.size();
        // 読み込めない画像は、プールが代わりの画像を返す(メッシュを上げるときと同じ)。枠が足りないときだけ失敗する。
        bool loaded = true;
        if (dynamic) {
            rs::render::InstanceMatOverride discard;
            loaded = batch.PreloadTextureOverride(device, upload, material.texturePath, material.normalPath,
                                                  material.ormPath, discard);
        } else if (index < batch.MaterialData().size() && batch.MaterialData()[index].tex[1] == 0) {
            loaded = batch.BindMaterialTexture(device, upload, index, material.texturePath, material.normalPath,
                                               material.ormPath);
        }
        if (loaded) return;
        ClearTextures(material);
        ++out.failedTextures;
    });

    // 2) 動的材質ごとの値。土台は結合バッファの材質で、色と UV は行の材質、画像は上で張ったものを使う。
    const std::vector<rs::render::MatData>& base = batch.MaterialData();
    out.values.resize(dynamicIndices.size());
    for (size_t slot = 0; slot < dynamicIndices.size(); ++slot) {
        const uint32_t index = dynamicIndices[slot];
        if (index >= base.size() || index >= definition.mesh.materials.size()) continue;
        rs::render::InstanceMatOverride& value = out.values[slot];
        value = base[index];
        std::fill(std::begin(value.tex), std::end(value.tex), 0u);
        const rs::render::Material& material = RowMaterialOrBase(definition, row, index);
        rs::render::InitMatDataFromMaterial(material, value);
        const bool textured = !material.texturePath.empty() &&
            batch.ApplyPreloadedTextureOverride(material.texturePath, material.normalPath, material.ormPath, value);
        if (!textured) {
            value.flags[0] = value.flags[1] = 0.0f;
            value.tex[1] = 0u;
            continue;
        }
        // 法線・ORM を使うのは、行の材質が持つときだけ(同じ base を別の組で張った枠を使い回さない)。
        if (material.normalPath.empty()) value.flags[0] = 0.0f;
        if (material.ormPath.empty()) value.flags[1] = 0.0f;
    }

    // 3) 描くサブメッシュの列。
    std::vector<rs::render::SubMesh> submeshes;
    if (!BuildTrainRowSubmeshes(definition, row, batch, submeshes)) return false;
    out.submeshSequence = batch.RegisterSubmeshSequence(submeshes);
    out.ok = true;
    return true;
}

void CollectStaticRowTexturePaths(const rs::legacy_plugin::PluginRenderDefinition& definition,
                                  const StaticVariantDraw& draw, std::vector<std::string>& out) {
    rs::render::TextureManager& textureManager = rs::render::GetTextureManager();
    ForEachDrawnRowMaterial(definition, draw.row, [&](uint32_t, const rs::render::Material& material) {
        if (material.texturePath.empty() || textureManager.IsKnownFailed(material.texturePath) ||
            textureManager.HasResident(material.texturePath, material.normalPath, material.ormPath)) return;
        out.push_back(material.texturePath);
        if (!material.normalPath.empty()) out.push_back(material.normalPath);
        if (!material.ormPath.empty()) out.push_back(material.ormPath);
    });
}

} // namespace rs::app
