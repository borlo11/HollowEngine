#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <utility>

namespace hollow {

class D3D11Renderer;

class VertexBuffer final {
public:
    VertexBuffer(const VertexBuffer&) = delete;
    VertexBuffer& operator=(const VertexBuffer&) = delete;
    VertexBuffer(VertexBuffer&&) noexcept = default;
    VertexBuffer& operator=(VertexBuffer&&) noexcept = default;
    ~VertexBuffer() = default;

private:
    friend class D3D11Renderer;

    VertexBuffer(Microsoft::WRL::ComPtr<ID3D11Buffer> buffer, UINT vertexCount) noexcept
        : buffer_(std::move(buffer)), vertexCount_(vertexCount) {}

    Microsoft::WRL::ComPtr<ID3D11Buffer> buffer_;
    UINT vertexCount_;
};

} // namespace hollow
