//
// IndexGeneration.h - グラフ・ワープの表の「世代」の採番。
//
// 世代は、作られた(または作り直された)たびに、プロセス全体で一意な新しい値になる。同じ値なら、
// 同じ内容(コピーされたものを含む)。前方 span を使い回してよいかの鍵に使う。
//
#pragma once

#include <atomic>
#include <cstdint>

namespace rs::world {

inline uint64_t NewIndexGeneration() {
    static std::atomic<uint64_t> next{1};
    return next.fetch_add(1);
}

}  // namespace rs::world
