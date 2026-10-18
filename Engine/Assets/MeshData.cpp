#include "Engine/Assets/MeshData.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <utility>

namespace hollow {
namespace {

[[nodiscard]] Error Corrupt(std::string message) {
    return MakeError(ErrorCode::CorruptData, "Invalid mesh: " + std::move(message));
}

template <std::size_t N>
[[nodiscard]] bool AllFinite(const std::array<float, N>& values) noexcept {
    return std::all_of(values.begin(), values.end(), [](float v) { return std::isfinite(v); });
}

} // namespace

Result<void> ValidateMeshData(const MeshData& mesh) {
    if (mesh.vertices.empty()) {
        return Corrupt("it has no vertices.");
    }
    if (mesh.vertices.size() > kMaxMeshVertices) {
        return MakeError(ErrorCode::ResourceLimit, "Invalid mesh: it has " + std::to_string(mesh.vertices.size())
            + " vertices, more than the limit of " + std::to_string(kMaxMeshVertices) + ".");
    }
    if (mesh.indices.empty()) {
        return Corrupt("it has no indices (no triangles).");
    }
    if (mesh.indices.size() > kMaxMeshIndices) {
        return MakeError(ErrorCode::ResourceLimit, "Invalid mesh: it has " + std::to_string(mesh.indices.size())
            + " indices, more than the limit of " + std::to_string(kMaxMeshIndices) + ".");
    }
    if (mesh.indices.size() % 3 != 0) {
        return Corrupt("the index count " + std::to_string(mesh.indices.size())
            + " is not a multiple of three.");
    }
    const std::size_t vertexCount = mesh.vertices.size();
    for (std::size_t i = 0; i < mesh.indices.size(); ++i) {
        if (mesh.indices[i] >= vertexCount) {
            return MakeError(ErrorCode::OutOfRange, "Invalid mesh: index " + std::to_string(i) + " has the value "
                + std::to_string(mesh.indices[i]) + ", but the mesh has only " + std::to_string(vertexCount)
                + " vertices.");
        }
    }
    for (std::size_t i = 0; i < vertexCount; ++i) {
        const ColoredVertex& vertex = mesh.vertices[i];
        if (!AllFinite(vertex.position)) {
            return Corrupt("vertex " + std::to_string(i) + " has a non-finite position.");
        }
        if (!AllFinite(vertex.uv)) {
            return Corrupt("vertex " + std::to_string(i) + " has non-finite texture coordinates.");
        }
        if (!AllFinite(vertex.color)) {
            return Corrupt("vertex " + std::to_string(i) + " has a non-finite color.");
        }
    }
    return {};
}

MeshBounds ComputeBounds(std::span<const ColoredVertex> vertices) noexcept {
    MeshBounds bounds;
    if (vertices.empty()) {
        return bounds;
    }
    bounds.min = {vertices[0].position[0], vertices[0].position[1], vertices[0].position[2]};
    bounds.max = bounds.min;
    for (const ColoredVertex& vertex : vertices) {
        bounds.min.x = std::min(bounds.min.x, vertex.position[0]);
        bounds.min.y = std::min(bounds.min.y, vertex.position[1]);
        bounds.min.z = std::min(bounds.min.z, vertex.position[2]);
        bounds.max.x = std::max(bounds.max.x, vertex.position[0]);
        bounds.max.y = std::max(bounds.max.y, vertex.position[1]);
        bounds.max.z = std::max(bounds.max.z, vertex.position[2]);
    }
    return bounds;
}

MeshBounds Union(const MeshBounds& a, const MeshBounds& b) noexcept {
    MeshBounds result;
    result.min = {std::min(a.min.x, b.min.x), std::min(a.min.y, b.min.y), std::min(a.min.z, b.min.z)};
    result.max = {std::max(a.max.x, b.max.x), std::max(a.max.y, b.max.y), std::max(a.max.z, b.max.z)};
    return result;
}

Result<MeshData> MakeBoxMeshData(const DirectX::XMFLOAT3& min, const DirectX::XMFLOAT3& max) {
    const std::array<float, 3> low{min.x, min.y, min.z};
    const std::array<float, 3> high{max.x, max.y, max.z};
    for (std::size_t axis = 0; axis < 3; ++axis) {
        if (!std::isfinite(low[axis]) || !std::isfinite(high[axis])) {
            return MakeError(ErrorCode::InvalidArgument, "A box needs finite corners.");
        }
        if (!(low[axis] < high[axis])) {
            return MakeError(ErrorCode::InvalidArgument, "A box needs min < max on every axis (axis "
                + std::to_string(axis) + " has " + std::to_string(low[axis]) + " .. " + std::to_string(high[axis])
                + ").");
        }
    }
    std::array<float, 3> center{};
    std::array<float, 3> half{};
    for (std::size_t axis = 0; axis < 3; ++axis) {
        center[axis] = static_cast<float>((static_cast<double>(low[axis]) + static_cast<double>(high[axis])) * 0.5);
        // Both stay representable: |center| <= max(|low|, |high|) and half <= FLT_MAX.
        half[axis] = static_cast<float>((static_cast<double>(high[axis]) - static_cast<double>(low[axis])) * 0.5);
    }

    // For each face: the outward normal and the directions of the face's right and up as seen from
    // outside (cross(right, up) = -normal in the left-handed engine space, which makes the corner
    // order top-left, top-right, bottom-right, bottom-left clockwise).
    struct Face {
        std::array<float, 3> normal;
        std::array<float, 3> right;
        std::array<float, 3> up;
    };
    static constexpr std::array<Face, 6> kFaces{{
        {{0.0f, 0.0f, -1.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},  // front (-Z)
        {{0.0f, 0.0f, 1.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},  // back (+Z)
        {{-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f}}, // left (-X)
        {{1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}},   // right (+X)
        {{0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}},   // top (+Y)
        {{0.0f, -1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}}, // bottom (-Y)
    }};
    static constexpr std::array<std::array<float, 2>, 4> kUv{{{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}}};
    static constexpr std::array<std::array<float, 2>, 4> kCorner{{{-1.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, -1.0f}, {-1.0f, -1.0f}}};

    MeshData mesh;
    mesh.vertices.reserve(24);
    mesh.indices.reserve(36);
    for (const Face& face : kFaces) {
        float faceCenter[3];
        float rightHalf[3];
        float upHalf[3];
        for (std::size_t axis = 0; axis < 3; ++axis) {
            faceCenter[axis] = center[axis] + face.normal[axis] * half[axis];
            rightHalf[axis] = face.right[axis] * half[axis];
            upHalf[axis] = face.up[axis] * half[axis];
        }
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        for (std::size_t corner = 0; corner < 4; ++corner) {
            const float sideways = kCorner[corner][0];
            const float vertical = kCorner[corner][1];
            std::array<float, 3> position{};
            for (std::size_t axis = 0; axis < 3; ++axis) {
                position[axis] = faceCenter[axis] + sideways * rightHalf[axis] + vertical * upHalf[axis];
            }
            mesh.vertices.emplace_back(position, std::array<float, 4>{1.0f, 1.0f, 1.0f, 1.0f}, kUv[corner], face.normal);
        }
        for (const std::uint32_t offset : {0u, 1u, 2u, 0u, 2u, 3u}) {
            mesh.indices.push_back(base + offset);
        }
    }
    return mesh;
}

} // namespace hollow
