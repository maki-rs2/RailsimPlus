#include "NumberedName.h"

namespace rs::world {

std::string NextNumberedName(std::string_view prefix,
                             const std::unordered_set<std::string>& usedNames, std::string_view suffix) {
    for (size_t number = 1;; ++number) {
        std::string name(prefix);
        name += std::to_string(number);
        name += suffix;
        if (!usedNames.contains(name)) return name;
    }
}

std::string NextNumberedNameFromPattern(std::string_view pattern,
                                        const std::unordered_set<std::string>& usedNames, std::string_view marker) {
    const std::size_t at = pattern.find(marker);
    if (at == std::string_view::npos) return std::string(pattern);
    return NextNumberedName(pattern.substr(0, at), usedNames, pattern.substr(at + marker.size()));
}

}  // namespace rs::world
