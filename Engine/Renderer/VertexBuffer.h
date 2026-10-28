#pragma once

#include "Engine/Assets/MeshData.h"

#include <d3d11.h>
#include <wrl/client.h>

#include <cstdint>
#include <utility>

namespace hollow {

class D3D11Renderer;

class VertexBuffer final {
public:
    VertexBuffer(const VertexBuffer&) = delete;
    VertexBuffer& operator=(const VertexBuffer&) = delete;
    VertexBuffer(VertexBuffer&& other) noexcept
        : buffer_(std::move(other.buffer_)), vertexCount_(other.vertexCount_), bounds_(other.bounds_) {
        other.vertexCount_ = 0;
    }
    VertexBuffer& operator=(VertexBuffer&& other) noexcept {
        if (this != &other) {
            buffer_ = std::move(other.buffer_);
            vertexCount_ = other.vertexCount_;
            bounds_ = other.bounds_;
            other.vertexCount_ = 0;
        }
        return *this;
    }
    ~VertexBuffer() = default;

    [[nodiscard]] std::uint32_t VertexCount() const noexcept { return vertexCount_; }
    [[nodiscard]] const MeshBounds& Bounds() const noexcept { return bounds_; }

private:
    friend class D3D11Renderer;
    VertexBuffer(Microsoft::WRL::ComPtr<ID3D11Buffer> buffer, std::uint32_t vertexCount, MeshBounds bounds) noexcept
        : buffer_(std::move(buffer)), vertexCount_(vertexCount), bounds_(bounds) {}

    Microsoft::WRL::ComPtr<ID3D11Buffer> buffer_;
    std::uint32_t vertexCount_ = 0;
    MeshBounds bounds_{};
};

} // namespace hollow
