#pragma once

#include "Engine/Renderer/Material.h"
#include "Engine/Renderer/Mesh.h"

#include <DirectXMath.h>

namespace hollow {

struct RenderItem {
    MeshHandle mesh;
    // Optional material is held separately so world-only aggregate initialization remains stable.
    DirectX::XMFLOAT4X4 world{

        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };
    MaterialHandle material;
};

} // namespace hollow
