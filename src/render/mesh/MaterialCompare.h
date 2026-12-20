//
// MaterialCompare.h - Material の比較
//
#pragma once

#include <algorithm>
#include <iterator>

#include "Mesh.h"

namespace rs::render {

// ambient と name 以外のフィールドがすべて等しいか。MeshAssembler が、同じ見た目の
// マテリアルを1つに束ねるかの判定に使う。
// Material::operator== を基にするので、フィールドが増えても比べ漏れない。
inline bool MaterialsEqualForMerge(const Material& a, const Material& b) {
    Material aligned = a;
    std::copy(std::begin(b.ambient), std::end(b.ambient), std::begin(aligned.ambient));
    aligned.name = b.name;
    return aligned == b;
}

} // namespace rs::render
