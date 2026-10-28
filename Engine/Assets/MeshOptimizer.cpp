#include "Engine/Assets/MeshOptimizer.h"

#include <meshoptimizer.h>

#include <type_traits>
#include <vector>

namespace hollow {

Result<MeshData> OptimizeMeshData(const MeshData& source) {
    if (auto valid = ValidateMeshData(source); !valid) {
        return valid.GetError();
    }

    // Binary equivalence includes every byte. ColoredVertex has no padding: twelve floats,
    // with offsets/size checked in its header. Preserve normals/UV seams and vertex colors.
    static_assert(std::is_trivially_copyable_v<ColoredVertex>);
    static_assert(sizeof(ColoredVertex) == 12 * sizeof(float));
    std::vector<unsigned int> remap(source.vertices.size());
    const std::size_t uniqueCount = meshopt_generateVertexRemap(remap.data(), source.indices.data(),
        source.indices.size(), source.vertices.data(), source.vertices.size(), sizeof(ColoredVertex));

    MeshData optimized;
    optimized.vertices.resize(uniqueCount);
    optimized.indices.resize(source.indices.size());
    meshopt_remapVertexBuffer(optimized.vertices.data(), source.vertices.data(),
        source.vertices.size(), sizeof(ColoredVertex), remap.data());
    meshopt_remapIndexBuffer(optimized.indices.data(), source.indices.data(), source.indices.size(), remap.data());

    meshopt_optimizeVertexCache(optimized.indices.data(), optimized.indices.data(),
        optimized.indices.size(), optimized.vertices.size());
    const std::size_t fetchedCount = meshopt_optimizeVertexFetch(optimized.vertices.data(),
        optimized.indices.data(), optimized.indices.size(), optimized.vertices.data(),
        optimized.vertices.size(), sizeof(ColoredVertex));
    optimized.vertices.resize(fetchedCount);
    if (auto valid = ValidateMeshData(optimized); !valid) {
        return MakeError(ErrorCode::Internal, "Mesh optimization produced invalid data: " + valid.GetError().message);
    }
    return optimized;
}

} // namespace hollow
