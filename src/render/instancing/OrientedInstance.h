//
// OrientedInstance.h - 向きを変える静的インスタンス1つ分の行列
//
#pragma once

namespace rs::render {

struct OrientedInstance {
    float world[16];     // 描く行列
    float placement[16]; // 向きを反映する前の配置の行列(フレームをまたいだ個体の識別に使う)
};

} // namespace rs::render
