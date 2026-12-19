#pragma once

#include <filesystem>

namespace astra {

// Validate external files referenced by a model before an export claims that
// the model is self-contained. This is CPU-only; GPU resource creation stays in
// ModelLoader. Formats that cannot be parsed are left to the exporter's
// existing byte-copy path rather than being mistaken for validated assets.
void ValidateModelDependencies(const std::filesystem::path& model);

} // namespace astra
