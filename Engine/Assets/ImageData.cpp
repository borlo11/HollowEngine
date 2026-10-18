#include "Engine/Assets/ImageData.h"

#include <string>

namespace hollow {

Result<std::size_t> ValidateImageSize(std::uint32_t width, std::uint32_t height) {
    if (width == 0 || height == 0) {
        return MakeError(ErrorCode::InvalidArgument, "Image dimensions must be nonzero (got "
            + std::to_string(width) + " x " + std::to_string(height) + ").");
    }
    if (width > kMaxImageDimension || height > kMaxImageDimension) {
        return MakeError(ErrorCode::ResourceLimit, "Image dimensions " + std::to_string(width)
            + " x " + std::to_string(height) + " exceed the "
            + std::to_string(kMaxImageDimension) + " pixel limit per edge.");
    }
    // Both factors are <= 16384, so the 64-bit product cannot overflow.
    const std::uint64_t pixels = static_cast<std::uint64_t>(width) * height;
    if (pixels > kMaxImagePixels) {
        return MakeError(ErrorCode::ResourceLimit, "Image " + std::to_string(width) + " x "
            + std::to_string(height) + " has more than " + std::to_string(kMaxImagePixels)
            + " pixels.");
    }
    return static_cast<std::size_t>(pixels * 4ull);
}

Result<void> ValidateImage(const ImageData& image) {
    const auto size = ValidateImageSize(image.width, image.height);
    if (!size) {
        return size.GetError();
    }
    if (image.pixels.size() != size.Value()) {
        return MakeError(ErrorCode::InvalidArgument, "Image pixel buffer holds "
            + std::to_string(image.pixels.size()) + " bytes but a " + std::to_string(image.width)
            + " x " + std::to_string(image.height) + " RGBA8 image needs "
            + std::to_string(size.Value()) + ".");
    }
    return {};
}

Result<ImageData> MakeImage(std::uint32_t width, std::uint32_t height,
        std::vector<std::uint8_t> rgbaPixels) {
    ImageData image;
    image.width = width;
    image.height = height;
    image.pixels = std::move(rgbaPixels);
    if (auto valid = ValidateImage(image); !valid) {
        return valid.GetError();
    }
    return image;
}

} // namespace hollow
