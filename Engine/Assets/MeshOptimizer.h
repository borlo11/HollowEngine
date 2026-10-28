#pragma once

#include "Engine/Assets/MeshData.h"

namespace hollow {

// Lossless static-mesh preparation for the existing 48-byte vertex / uint32 index layout.
// Validates before calling meshoptimizer, merges byte-identical vertices, improves triangle
// locality, then reorders vertices for first use and removes unused vertices. All attributes,
// triangle winding and triangle multiplicity are preserved; triangle/vertex order may change.
// Call separately for each material/draw range. No quantization, simplification or compression.
// The source is unchanged, including on failure.
[[nodiscard]] Result<MeshData> OptimizeMeshData(const MeshData& source);

} // namespace hollow
