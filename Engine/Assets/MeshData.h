#pragma once

#include "Engine/Core/Result.h"
#include "Engine/Renderer/ColoredVertex.h"

#include <DirectXMath.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace hollow {

// Limits for one mesh. A Direct3D 11 buffer may hold at most 128 MiB, which is 2.79 million
// 48-byte vertices; the cap leaves comfortable room and keeps index arithmetic far from overflow.
inline constexpr std::size_t kMaxMeshVertices = 2'000'000;
inline constexpr std::size_t kMaxMeshIndices = 12'000'000;

// CPU-side triangle mesh: the result of a loader and the input of the GPU upload
// (D3D11Renderer::CreateMesh(const MeshData&)). It owns plain vectors, needs no Direct3D and is
// what the asset tests inspect without a GPU. Triangles are listed in the engine's winding
// (clockwise when seen from the front, the side the vertex normals point to).
struct MeshData {
    std::vector<ColoredVertex> vertices;
    std::vector<std::uint32_t> indices;

    [[nodiscard]] std::size_t TriangleCount() const noexcept { return indices.size() / 3; }
};

// Axis-aligned box around some vertices, in the mesh's own space.
struct MeshBounds {
    DirectX::XMFLOAT3 min{0.0f, 0.0f, 0.0f};
    DirectX::XMFLOAT3 max{0.0f, 0.0f, 0.0f};
};

// Checks everything the GPU upload relies on, so a bad mesh becomes an error *before* any
// Direct3D resource exists:
//   * at least one vertex and one triangle, within kMaxMeshVertices / kMaxMeshIndices;
//   * an index count that is a multiple of three;
//   * every index smaller than the vertex count (the first offender is named);
//   * finite positions, texture coordinates and colors.
// Normals are not checked: a zero or non-finite normal is legal and rendered with the flat
// geometric normal (see ColoredVertex).
[[nodiscard]] Result<void> ValidateMeshData(const MeshData& mesh);

// Smallest box containing all positions (zero-sized at the origin for an empty span). Callers
// pass validated vertices.
[[nodiscard]] MeshBounds ComputeBounds(std::span<const ColoredVertex> vertices) noexcept;

// Smallest box containing both boxes.
[[nodiscard]] MeshBounds Union(const MeshBounds& a, const MeshBounds& b) noexcept;

// A closed box with hard edges: 24 vertices (four per face, so each face keeps its own normal), 12
// triangles in the engine's winding, white vertex color, and texture coordinates 0..1 on every face
// with the image upright and unmirrored as seen from outside (the layout of Game/CubeGeometry.h).
// `min` must be smaller than `max` on every axis and all values finite (InvalidArgument otherwise).
// The engine uses it for its fallback model; tests use it as a mesh with exactly known geometry.
[[nodiscard]] Result<MeshData> MakeBoxMeshData(const DirectX::XMFLOAT3& min, const DirectX::XMFLOAT3& max);

} // namespace hollow
