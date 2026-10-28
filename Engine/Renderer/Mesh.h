#pragma once

#include "Engine/Renderer/IndexBuffer.h"
#include "Engine/Renderer/RenderHandles.h"
#include "Engine/Renderer/VertexBuffer.h"

#include <cstdint>
#include <memory>
#include <optional>

namespace hollow {

class D3D11Renderer;

class Mesh final {
public:
    Mesh(const Mesh&) = delete;
    Mesh& operator=(const Mesh&) = delete;
    Mesh(Mesh&&) = delete;
    Mesh& operator=(Mesh&&) = delete;
    ~Mesh() = default;

    [[nodiscard]] bool IsIndexed() const noexcept { return indices_.has_value(); }
    [[nodiscard]] std::uint32_t VertexCount() const noexcept { return vertices_.VertexCount(); }
    [[nodiscard]] const MeshBounds& Bounds() const noexcept { return vertices_.Bounds(); }
    [[nodiscard]] std::uint32_t IndexCount() const noexcept {
        return indices_ ? indices_->IndexCount() : 0;
    }

private:
    friend class D3D11Renderer;
    explicit Mesh(VertexBuffer&& vertices) noexcept : vertices_(std::move(vertices)) {}
    Mesh(VertexBuffer&& vertices, IndexBuffer&& indices) noexcept
        : vertices_(std::move(vertices)), indices_(std::move(indices)) {}

    VertexBuffer vertices_;
    std::optional<IndexBuffer> indices_;
};

} // namespace hollow
