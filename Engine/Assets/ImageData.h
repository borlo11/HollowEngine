#pragma once

#include "Engine/Core/Result.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace hollow {

// Largest accepted texture edge (Direct3D 11 feature level 11.0 limit) and a cap on the total
// decoded size so a hostile or corrupt header cannot request gigabytes of memory.
inline constexpr std::uint32_t kMaxImageDimension = 16384;
inline constexpr std::uint64_t kMaxImagePixels = 64ull * 1024ull * 1024ull; // 256 MiB of RGBA8
// Largest encoded file the loader reads into memory. A BMP at the pixel cap is about 256 MiB; PNG
// and JPEG files of that image are far smaller.
inline constexpr std::uint64_t kMaxEncodedImageBytes = 512ull * 1024ull * 1024ull;

// CPU-side decoded image: RGBA8, straight (non-premultiplied) alpha, tightly packed rows with
// stride width * 4, first row = top of the image (Direct3D texture orientation).
struct ImageData {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> pixels;

    [[nodiscard]] std::size_t RowPitch() const noexcept { return static_cast<std::size_t>(width) * 4; }
};

// Validates dimensions with overflow-safe arithmetic and returns the RGBA8 byte size.
[[nodiscard]] Result<std::size_t> ValidateImageSize(std::uint32_t width, std::uint32_t height);
// Validates that the pixel buffer matches the dimensions exactly.
[[nodiscard]] Result<void> ValidateImage(const ImageData& image);
// Builds an image from raw RGBA8 bytes, validating size and buffer length.
[[nodiscard]] Result<ImageData> MakeImage(std::uint32_t width, std::uint32_t height,
    std::vector<std::uint8_t> rgbaPixels);

} // namespace hollow
