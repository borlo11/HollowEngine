#pragma once

#include "Engine/Assets/ImageData.h"
#include "Engine/Core/Result.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace hollow {

enum class ColorSpace {
    Srgb,   // 8-bit values are sRGB-encoded colors; averaged in linear light.
    Linear, // 8-bit values are plain data (or already linear); averaged directly.
};

struct MipLevelInfo {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::size_t offset = 0;   // byte offset into MipChain::pixels
    std::size_t rowPitch = 0; // width * 4
};

// All mip levels of one image in a single tightly packed RGBA8 buffer (level 0 first).
struct MipChain {
    std::vector<MipLevelInfo> levels;
    std::vector<std::uint8_t> pixels;

    [[nodiscard]] const std::uint8_t* LevelData(std::size_t level) const noexcept {
        return pixels.data() + levels[level].offset;
    }
};

// Number of levels in a full chain: 1 + floor(log2(max(width, height))) (Direct3D convention).
[[nodiscard]] std::uint32_t MipLevelCount(std::uint32_t width, std::uint32_t height) noexcept;

// Exact piecewise sRGB transfer functions (IEC 61966-2-1), clamped to [0, 1].
[[nodiscard]] float SrgbToLinear(float encoded) noexcept;
[[nodiscard]] float LinearToSrgb(float linear) noexcept;

// Builds the mip chain on the CPU with an area-weighted box filter (exact 2x2 average for even
// sizes, fractional weights for odd sizes). RGB is averaged in linear light for ColorSpace::Srgb;
// alpha is always averaged linearly and is not alpha-weighted (the engine does not blend).
// With generateMips == false the chain holds only the base level (a copy of the image).
[[nodiscard]] Result<MipChain> BuildMipChain(const ImageData& image, ColorSpace colorSpace,
    bool generateMips);

} // namespace hollow
