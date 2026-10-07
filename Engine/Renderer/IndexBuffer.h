#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <cstdint>
#include <utility>

namespace hollow {

class D3D11Renderer;

class IndexBuffer final {
public:
    IndexBuffer(const IndexBuffer&) = delete;
    IndexBuffer& operator=(const IndexBuffer&) = delete;
    IndexBuffer(IndexBuffer&& other) noexcept
        : buffer_(std::move(other.buffer_)), indexCount_(other.indexCount_), maxIndex_(other.maxIndex_) {
        other.indexCount_ = 0;
        other.maxIndex_ = 0;
    }
    IndexBuffer& operator=(IndexBuffer&& other) noexcept {
        if (this != &other) {
            buffer_ = std::move(other.buffer_);
            indexCount_ = other.indexCount_;
            maxIndex_ = other.maxIndex_;
            other.indexCount_ = 0;
            other.maxIndex_ = 0;
        }
        return *this;
    }
    ~IndexBuffer() = default;

    [[nodiscard]] std::uint32_t IndexCount() const noexcept { return indexCount_; }

private:
    friend class D3D11Renderer;
    IndexBuffer(Microsoft::WRL::ComPtr<ID3D11Buffer> buffer,
                std::uint32_t indexCount, std::uint32_t maxIndex) noexcept
        : buffer_(std::move(buffer)), indexCount_(indexCount), maxIndex_(maxIndex) {}

    Microsoft::WRL::ComPtr<ID3D11Buffer> buffer_;
    std::uint32_t indexCount_ = 0;
    std::uint32_t maxIndex_ = 0;
};

} // namespace hollow
