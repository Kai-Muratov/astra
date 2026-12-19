#pragma once

#include <string>
#include <utility>

namespace astra {

// CPU-only test double. Production targets use src/graphics/Texture.h.
struct Texture {
    explicit Texture(std::string name = {}) : Name(std::move(name)) {}
    std::string Name;
};

} // namespace astra
