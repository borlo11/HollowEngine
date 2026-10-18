#include "Engine/Assets/MipChain.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace hollow {

float SrgbToLinear(float encoded) noexcept {
    if (!(encoded > 0.0f)) {
        return 0.0f; // also maps NaN to 0
    }
    if (encoded >= 1.0f) {
        return 1.0f;
    }
    const double value = encoded;
    return static_cast<float>(value <= 0.04045 ? value / 12.92
                                               : std::pow((value + 0.055) / 1.055, 2.4));
}

float LinearToSrgb(float linear) noexcept {
    if (!(linear > 0.0f)) {
        return 0.0f;
    }
    if (linear >= 1.0f) {
        return 1.0f;
    }
    const double value = linear;
    return static_cast<float>(value <= 0.0031308 ? value * 12.92
                                                 : 1.055 * std::pow(value, 1.0 / 2.4) - 0.055);
}

std::uint32_t MipLevelCount(std::uint32_t width, std::uint32_t height) noexcept {
    std::uint32_t largest = std::max(width, height);
    std::uint32_t levels = 0;
    while (largest != 0) {
        ++levels;
        largest >>= 1;
    }
    return levels;
}

namespace {

struct ColorTables {
    std::array<float, 256> srgbDecode{};
    std::array<float, 256> linearDecode{};
    // thresholds[b] is the linear value above which the nearest sRGB code is b + 1.
    std::array<float, 255> srgbThresholds{};

    ColorTables() {
        for (std::size_t i = 0; i < 256; ++i) {
            const float normalized = static_cast<float>(i) / 255.0f;
            srgbDecode[i] = SrgbToLinear(normalized);
            linearDecode[i] = normalized;
        }
        for (std::size_t i = 0; i < 255; ++i) {
            srgbThresholds[i] = SrgbToLinear((static_cast<float>(i) + 0.5f) / 255.0f);
        }
    }
};

const ColorTables& Tables() {
    static const ColorTables tables;
    return tables;
}

std::uint8_t EncodeSrgb(float linear) {
    if (!(linear > 0.0f)) {
        return 0;
    }
    const auto& thresholds = Tables().srgbThresholds;
    const auto position = std::upper_bound(thresholds.begin(), thresholds.end(), linear);
    return static_cast<std::uint8_t>(position - thresholds.begin());
}

std::uint8_t EncodeLinear(float value) {
    if (!(value > 0.0f)) {
        return 0;
    }
    if (value >= 1.0f) {
        return 255;
    }
    return static_cast<std::uint8_t>(std::lround(value * 255.0f));
}

// Source-pixel weights for every destination pixel along one axis (area-weighted box filter).
struct AxisFilter {
    std::vector<std::uint32_t> first;
    std::vector<std::uint32_t> count;
    std::vector<std::size_t> weightOffset;
    std::vector<float> weights;
};

AxisFilter MakeAxisFilter(std::uint32_t sourceSize, std::uint32_t destinationSize) {
    AxisFilter filter;
    filter.first.resize(destinationSize);
    filter.count.resize(destinationSize);
    filter.weightOffset.resize(destinationSize);
    const double scale = static_cast<double>(sourceSize) / static_cast<double>(destinationSize);
    for (std::uint32_t d = 0; d < destinationSize; ++d) {
        const double low = static_cast<double>(d) * scale;
        const double high = static_cast<double>(d + 1) * scale;
        const auto begin = static_cast<std::uint32_t>(std::floor(low));
        const auto end = std::min(static_cast<std::uint32_t>(std::ceil(high)), sourceSize);
        filter.first[d] = begin;
        filter.count[d] = end > begin ? end - begin : 1u;
        filter.weightOffset[d] = filter.weights.size();
        for (std::uint32_t i = begin; i < begin + filter.count[d]; ++i) {
            const double overlap = std::min(high, static_cast<double>(i) + 1.0)
                - std::max(low, static_cast<double>(i));
            filter.weights.push_back(static_cast<float>(std::max(overlap, 0.0) / scale));
        }
    }
    return filter;
}

void Downsample(const std::uint8_t* source, std::uint32_t sourceWidth, std::uint32_t sourceHeight,
        std::uint8_t* destination, std::uint32_t destinationWidth, std::uint32_t destinationHeight,
        ColorSpace colorSpace) {
    const AxisFilter horizontal = MakeAxisFilter(sourceWidth, destinationWidth);
    const AxisFilter vertical = MakeAxisFilter(sourceHeight, destinationHeight);
    const auto& tables = Tables();
    const float* decode = colorSpace == ColorSpace::Srgb ? tables.srgbDecode.data()
                                                         : tables.linearDecode.data();
    const std::size_t sourcePitch = static_cast<std::size_t>(sourceWidth) * 4;
    const std::size_t destinationPitch = static_cast<std::size_t>(destinationWidth) * 4;
    std::vector<float> filteredRow(destinationPitch);
    std::vector<float> accumulated(destinationPitch);

    for (std::uint32_t y = 0; y < destinationHeight; ++y) {
        std::fill(accumulated.begin(), accumulated.end(), 0.0f);
        for (std::uint32_t k = 0; k < vertical.count[y]; ++k) {
            const float rowWeight = vertical.weights[vertical.weightOffset[y] + k];
            const std::uint8_t* row = source
                + static_cast<std::size_t>(vertical.first[y] + k) * sourcePitch;
            for (std::uint32_t x = 0; x < destinationWidth; ++x) {
                float r = 0.0f;
                float g = 0.0f;
                float b = 0.0f;
                float a = 0.0f;
                for (std::uint32_t j = 0; j < horizontal.count[x]; ++j) {
                    const float weight = horizontal.weights[horizontal.weightOffset[x] + j];
                    const std::uint8_t* pixel = row
                        + static_cast<std::size_t>(horizontal.first[x] + j) * 4;
                    r += weight * decode[pixel[0]];
                    g += weight * decode[pixel[1]];
                    b += weight * decode[pixel[2]];
                    a += weight * tables.linearDecode[pixel[3]];
                }
                float* out = &filteredRow[static_cast<std::size_t>(x) * 4];
                out[0] = r;
                out[1] = g;
                out[2] = b;
                out[3] = a;
            }
            for (std::size_t i = 0; i < destinationPitch; ++i) {
                accumulated[i] += rowWeight * filteredRow[i];
            }
        }
        std::uint8_t* outRow = destination + static_cast<std::size_t>(y) * destinationPitch;
        for (std::uint32_t x = 0; x < destinationWidth; ++x) {
            const float* in = &accumulated[static_cast<std::size_t>(x) * 4];
            std::uint8_t* out = outRow + static_cast<std::size_t>(x) * 4;
            if (colorSpace == ColorSpace::Srgb) {
                out[0] = EncodeSrgb(in[0]);
                out[1] = EncodeSrgb(in[1]);
                out[2] = EncodeSrgb(in[2]);
            } else {
                out[0] = EncodeLinear(in[0]);
                out[1] = EncodeLinear(in[1]);
                out[2] = EncodeLinear(in[2]);
            }
            out[3] = EncodeLinear(in[3]);
        }
    }
}

} // namespace

Result<MipChain> BuildMipChain(const ImageData& image, ColorSpace colorSpace, bool generateMips) {
    if (auto valid = ValidateImage(image); !valid) {
        return valid.GetError();
    }
    const std::uint32_t levelCount = generateMips ? MipLevelCount(image.width, image.height) : 1u;

    MipChain chain;
    chain.levels.reserve(levelCount);
    std::size_t totalBytes = 0;
    std::uint32_t width = image.width;
    std::uint32_t height = image.height;
    for (std::uint32_t level = 0; level < levelCount; ++level) {
        MipLevelInfo info;
        info.width = width;
        info.height = height;
        info.rowPitch = static_cast<std::size_t>(width) * 4;
        info.offset = totalBytes;
        chain.levels.push_back(info);
        totalBytes += info.rowPitch * height;
        width = std::max(1u, width >> 1);
        height = std::max(1u, height >> 1);
    }

    chain.pixels.resize(totalBytes);
    std::memcpy(chain.pixels.data(), image.pixels.data(), image.pixels.size());
    for (std::size_t level = 1; level < chain.levels.size(); ++level) {
        const MipLevelInfo& source = chain.levels[level - 1];
        const MipLevelInfo& destination = chain.levels[level];
        Downsample(chain.pixels.data() + source.offset, source.width, source.height,
            chain.pixels.data() + destination.offset, destination.width, destination.height,
            colorSpace);
    }
    return chain;
}

} // namespace hollow
