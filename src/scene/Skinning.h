#pragma once

#include <cstddef>

#include "core/Math.h"

namespace astra {

// Keep CPU validation, constant-buffer uploads and the HLSL Bones[64]
// declaration on the same explicitly documented palette contract.
inline constexpr std::size_t kMaxSkinJoints = 64;

constexpr std::size_t SkinPaletteSize(std::size_t jointCount) {
    return jointCount < kMaxSkinJoints ? jointCount : kMaxSkinJoints;
}

// glTF permits mixed meshes: only primitives with both attribute sets are
// skinned. Keeping this predicate shared makes that rule explicit and testable.
constexpr bool HasSkinningAttributes(bool hasJoints, bool hasWeights) {
    return hasJoints && hasWeights;
}

inline Mat4 ResolvePrimitiveWorld(const Mat4& root, const Mat4& nodeWorld, bool skinned) {
    // Skinned glTF vertices are already in model space after joint matrices;
    // unskinned primitives in the same mesh still need their node transform.
    return skinned ? root : root * nodeWorld;
}

} // namespace astra
