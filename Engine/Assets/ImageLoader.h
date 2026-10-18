#pragma once

#include "Engine/Assets/ImageData.h"
#include "Engine/Core/Result.h"

#include <cstdint>
#include <filesystem>
#include <span>
#include <string_view>

namespace hollow {

// Decodes PNG, JPEG and BMP images with the Windows Imaging Component into RGBA8 (straight
// alpha, 4 bytes per pixel, no row padding, top row first). Anything else - TIFF, GIF, ICO,
// DDS, HEIF, text files renamed to .png - is rejected with ErrorCode::Unsupported/CorruptData.
// EXIF orientation, embedded color profiles and gamma chunks are ignored: pixels are treated as
// sRGB. 16-bit and palettized sources are converted to 8-bit RGBA by WIC.
//
// PNG and JPEG data is checked for completeness before it is decoded (ImageContainer.h): WIC itself
// accepts a truncated or damaged file of those formats and returns a partly black image without
// reporting an error, so such a file is rejected here with ErrorCode::CorruptData instead. Files
// are read completely into memory (at most kMaxEncodedImageBytes) and that same buffer is decoded.
//
// Every failure is returned as a Result carrying the file name and the failing step; nothing in
// this API throws for bad input. COM is initialized per call and balanced before returning, so
// the functions may be called from any thread, including one where SDL already initialized COM.
[[nodiscard]] Result<ImageData> LoadImageFile(const std::filesystem::path& file);

// Same decoder for bytes already in memory; `label` names the source in error messages.
[[nodiscard]] Result<ImageData> DecodeImageMemory(std::span<const std::uint8_t> bytes,
    std::string_view label);

} // namespace hollow
