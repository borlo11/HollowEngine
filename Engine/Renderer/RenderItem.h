#pragma once

#include "Engine/Renderer/Mesh.h"

#include <DirectXMath.h>

namespace hollow {

struct RenderItem {
    MeshHandle mesh;
    DirectX::XMFLOAT4X4 world{
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };
};

} // namespace hollow
