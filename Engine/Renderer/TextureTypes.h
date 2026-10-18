#pragma once

#include "Engine/Assets/MipChain.h"

namespace hollow {

// How an image is turned into a GPU texture.
struct TextureOptions {
    // Srgb for color data (albedo): sampled in linear light by the shader, mipmaps averaged in
    // linear light. Linear for non-color data (normal maps, masks).
    ColorSpace colorSpace = ColorSpace::Srgb;
    bool generateMips = true;
};

enum class TextureFilter {
    Point,       // nearest texel, no mip blending (exact texels; used by pixel-exact tests)
    Bilinear,    // linear within a mip, nearest mip
    Trilinear,   // linear within and between mips
    Anisotropic, // trilinear + 8x anisotropic filtering (default)
};

enum class TextureAddress {
    Wrap,  // UVs outside [0, 1] repeat the texture (tiling)
    Clamp, // UVs outside [0, 1] repeat the edge texels
};

struct TextureSampling {
    TextureFilter filter = TextureFilter::Anisotropic;
    TextureAddress address = TextureAddress::Wrap;
};

} // namespace hollow
