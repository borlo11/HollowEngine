#pragma once

#include "Engine/Renderer/RenderHandles.h"

#include <DirectXMath.h>

namespace hollow {

// One draw submission: a shared mesh, its world matrix (row-vector convention, as produced by
// DirectXMath) and an optional shared material. Holds handles only, so render lists can be built
// by code that never sees Direct3D.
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
