#pragma once

#include <DirectXMath.h>

namespace hollow {

struct RenderTransform {
    // Row-major storage and row vectors: position * world * view * projection.
    DirectX::XMFLOAT4X4 worldViewProjection{
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };
};

} // namespace hollow
