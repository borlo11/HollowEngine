// GPU tests of textured rendering and the asset manager. Every expectation is computed on the
// CPU from the very pixels that were uploaded and then compared with what the Direct3D 11
// pipeline actually rendered into its render target (read back through RendererTestAccess).
//
// Geometry is drawn with identity matrices as screen-aligned quads whose edges lie on pixel
// boundaries of the 800x600 target, so the texel behind every pixel is known exactly.

#include "Engine/Assets/AssetManager.h"
#include "Engine/Assets/AssetResolver.h"
#include "Engine/Assets/ImageData.h"
#include "Engine/Assets/ImageLoader.h"
#include "Engine/Assets/MipChain.h"
#include "Game/CubeGeometry.h"

#include "GpuTestSupport.h"
#include "TestFiles.h"

#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace hollow;
using namespace hollow::test;

namespace {

const DirectX::XMFLOAT4 kWhite{1.0f, 1.0f, 1.0f, 1.0f};
constexpr TextureSampling kPointClamp{TextureFilter::Point, TextureAddress::Clamp};
constexpr TextureSampling kPointWrap{TextureFilter::Point, TextureAddress::Wrap};

RenderItem Item(const MeshHandle& mesh, const MaterialHandle& material = {}) {
    RenderItem item;
    item.mesh = mesh;
    item.material = material;
    return item;
}

CapturedFrame DrawOne(const MeshHandle& mesh, const MaterialHandle& material,
        const FrameMatrices& frame = {}) {
    const std::array<RenderItem, 1> items{{Item(mesh, material)}};
    return Gpu().Capture(items, frame);
}

MaterialHandle MakeMaterial(const TextureHandle& texture, TextureSampling sampling,
        DirectX::XMFLOAT4 baseColor = {1.0f, 1.0f, 1.0f, 1.0f}) {
    return Gpu().Renderer().CreateMaterial(baseColor, texture, sampling);
}

ImageData SolidImage(std::uint32_t width, std::uint32_t height, std::array<std::uint8_t, 4> rgba) {
    ImageData image;
    image.width = width;
    image.height = height;
    image.pixels.resize(static_cast<std::size_t>(width) * height * 4);
    for (std::size_t offset = 0; offset < image.pixels.size(); offset += 4) {
        std::copy(rgba.begin(), rgba.end(), image.pixels.begin() + static_cast<std::ptrdiff_t>(offset));
    }
    return image;
}

// Black/white chessboard with one-texel cells: the harshest input for minification.
ImageData ChessImage(std::uint32_t size) {
    ImageData image = SolidImage(size, size, {0, 0, 0, 255});
    for (std::uint32_t y = 0; y < size; ++y) {
        for (std::uint32_t x = 0; x < size; ++x) {
            if (((x + y) & 1u) == 0) {
                std::uint8_t* pixel = &image.pixels[(static_cast<std::size_t>(y) * size + x) * 4];
                pixel[0] = pixel[1] = pixel[2] = 255;
            }
        }
    }
    return image;
}

Rgba TexelOf(const ImageData& image, std::int64_t x, std::int64_t y) {
    const std::size_t offset = (static_cast<std::size_t>(y) * image.width + static_cast<std::size_t>(x)) * 4;
    return {image.pixels[offset], image.pixels[offset + 1], image.pixels[offset + 2], image.pixels[offset + 3]};
}

// Which texel a point sampler reads for texture coordinate (u, v), and whether the coordinate
// lies so close to a texel border that the exact texel is not certain (rasterizer rounding).
struct TexelLookup {
    std::int64_t x = 0;
    std::int64_t y = 0;
    bool nearBorder = false;
};

TexelLookup LookUp(const ImageData& image, const Uv& uv, TextureAddress address) {
    TexelLookup result;
    const auto resolve = [&](double coordinate, std::uint32_t size, std::int64_t& texel) {
        const double scaled = coordinate * static_cast<double>(size);
        const double cell = std::floor(scaled);
        const double fraction = scaled - cell;
        result.nearBorder = result.nearBorder || fraction < 0.06 || fraction > 0.94;
        const auto count = static_cast<std::int64_t>(size);
        const auto index = static_cast<std::int64_t>(cell);
        texel = address == TextureAddress::Wrap ? ((index % count) + count) % count
                                                : std::clamp<std::int64_t>(index, 0, count - 1);
    };
    resolve(uv.u, image.width, result.x);
    resolve(uv.v, image.height, result.y);
    return result;
}

// Compares every pixel of the quad's footprint with the texel the point sampler must read.
void RequireQuadMatchesImage(const CapturedFrame& frame, const Quad& quad, const ImageData& image,
        TextureAddress address, int tolerance, const std::string& label) {
    const PixelRect rect = FootprintOf(quad);
    std::size_t checked = 0;
    for (UINT y = rect.y0; y < rect.y1; ++y) {
        for (UINT x = rect.x0; x < rect.x1; ++x) {
            const Uv uv = UvAtPixel(quad, rect, x, y);
            const TexelLookup texel = LookUp(image, uv, address);
            if (texel.nearBorder) {
                continue;
            }
            const Rgba expected = TexelOf(image, texel.x, texel.y);
            const Rgba actual = PixelAt(frame, x, y);
            if (!Matches(actual, expected, tolerance)) {
                throw TestFailure(label + ": pixel (" + std::to_string(x) + "," + std::to_string(y)
                    + ") at uv (" + std::to_string(uv.u) + "," + std::to_string(uv.v) + ") shows "
                    + Describe(actual) + " but texel (" + std::to_string(texel.x) + ","
                    + std::to_string(texel.y) + ") is " + Describe(expected));
            }
            ++checked;
        }
    }
    const std::size_t total = static_cast<std::size_t>(rect.Width()) * rect.Height();
    Require(checked * 10 >= total * 7, label + ": too few pixels were comparable (" + std::to_string(checked)
        + " of " + std::to_string(total) + ")");
}

// Everything outside the footprint (with a one-pixel margin) must still be the clear color.
void RequireOutsideIsClear(const CapturedFrame& frame, const PixelRect& rect, const std::string& label) {
    const std::string text = label + " (outside the quad)";
    for (UINT y = 0; y < frame.height; ++y) {
        for (UINT x = 0; x < frame.width; ++x) {
            const bool nearOrInside = x + 1 >= rect.x0 && x <= rect.x1 && y + 1 >= rect.y0 && y <= rect.y1;
            if (!nearOrInside) {
                RequirePixel(frame, x, y, kClearPixel, 1, text);
            }
        }
    }
}

int Encode8(double linear) {
    return static_cast<int>(std::lround(LinearToSrgb(static_cast<float>(linear)) * 255.0f));
}

double Decode(int encoded8) {
    return SrgbToLinear(static_cast<float>(encoded8) / 255.0f);
}

double Decode(float encoded) {
    return SrgbToLinear(encoded);
}

// Renders one flat-colored quad and returns its (uniform) color.
Rgba RenderFlat(const MaterialHandle& material, const std::array<float, 4>& vertexColor = {1, 1, 1, 1}) {
    Quad quad;
    quad.color = vertexColor;
    const MeshHandle mesh = MakeQuadMesh(Gpu().Renderer(), quad);
    const CapturedFrame frame = DrawOne(mesh, material);
    const Rgba center = PixelAt(frame, 400, 300);
    for (const auto& [x, y] : std::array<std::array<UINT, 2>, 5>{{{260, 200}, {540, 200}, {260, 400}, {540, 400}, {401, 301}}}) {
        RequirePixel(frame, x, y, center, 0, "a flat quad has one color everywhere");
    }
    RequirePixel(frame, 100, 100, kClearPixel, 1, "outside the quad");
    return center;
}

std::size_t CountOccurrences(const std::string& text, const std::string& needle) {
    std::size_t count = 0;
    for (std::size_t at = text.find(needle); at != std::string::npos; at = text.find(needle, at + needle.size())) {
        ++count;
    }
    return count;
}

// An AssetManager with its own log, rooted at `root`.
class AssetHarness {
public:
    explicit AssetHarness(const std::filesystem::path& root)
        : logger_(log_), manager_(logger_, Gpu().Renderer(), MakeResolver(root)) {}
    AssetHarness() : logger_(log_), manager_(logger_, Gpu().Renderer(), MakeResolver(TestAssetsDirectory())) {}

    [[nodiscard]] AssetManager& Manager() noexcept { return manager_; }
    [[nodiscard]] std::string Log() const { return log_.str(); }

private:
    static std::optional<AssetResolver> MakeResolver(const std::filesystem::path& root) {
        auto resolver = AssetResolver::Create(root);
        return std::move(RequireValue(resolver));
    }

    std::ostringstream log_;
    Logger logger_;
    AssetManager manager_;
};

void RequireRejected(const Result<TextureHandle>& result, const std::string& needle) {
    Require(!result.HasValue(), "'" + needle + "' must be rejected");
    const Error& error = result.GetError();
    Require(error.code == ErrorCode::CorruptData || error.code == ErrorCode::Unsupported,
        "wrong error category: " + error.Describe());
    Require(error.message.find(needle) != std::string::npos,
        "the error names the offending file: " + error.Describe());
}

std::string ReadFile(const std::filesystem::path& path) {
    const auto bytes = ReadAllBytes(path);
    return std::string(bytes.begin(), bytes.end());
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Real files on screen
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(RealFiles_RenderTexelForTexel_PngBmpJpegAndConvertedFormats) {
    AssetHarness assets;
    const Quad quad;
    const MeshHandle mesh = MakeQuadMesh(Gpu().Renderer(), quad);
    const char* files[] = {"hollow_uvtest.png", "hollow_uvtest.bmp", "hollow_uvtest.jpg",
        "hollow_gray8.png", "hollow_gray16.png", "hollow_palette.png", "hollow_crate.png",
        "hollow_ground.png"};
    for (const char* name : files) {
        const std::string path = std::string("Textures/") + name;
        const TextureHandle texture = RequireValue(assets.Manager().LoadTexture(path));
        const ImageData reference = RequireValue(LoadImageFile(TestAssetsDirectory() / path));
        RequireEqual(texture->Width(), reference.width, path + " texture width");
        RequireEqual(texture->Height(), reference.height, path + " texture height");
        const CapturedFrame frame = DrawOne(mesh, MakeMaterial(texture, kPointClamp));
        RequireQuadMatchesImage(frame, quad, reference, TextureAddress::Clamp, 1, path);
        RequireOutsideIsClear(frame, FootprintOf(quad), path);
    }
}

HOLLOW_TEST(RealPng_IsUprightUnmirroredAndKeepsStraightAlpha) {
    AssetHarness assets;
    const TextureHandle texture = RequireValue(assets.Manager().LoadTexture("Textures/hollow_uvtest.png"));
    const Quad quad;
    const CapturedFrame frame = DrawOne(MakeQuadMesh(Gpu().Renderer(), quad), MakeMaterial(texture, kPointClamp));
    const PixelRect rect = FootprintOf(quad);
    const auto at = [&](double u, double v) {
        return std::pair<UINT, UINT>{rect.x0 + static_cast<UINT>(u * rect.Width()), rect.y0 + static_cast<UINT>(v * rect.Height())};
    };
    const auto check = [&](double u, double v, const Rgba& expected, const char* what) {
        const auto [x, y] = at(u, v);
        RequirePixel(frame, x, y, expected, 1, what);
    };
    check(0.25, 0.25, {255, 0, 0, 255}, "red quadrant is top-left");
    check(0.75, 0.25, {0, 255, 0, 255}, "green quadrant is top-right");
    check(0.25, 0.75, {0, 0, 255, 255}, "blue quadrant is bottom-left");
    check(0.60, 0.60, {255, 255, 0, 255}, "yellow quadrant is bottom-right");
    check(0.125, 0.125, {255, 255, 255, 255}, "the white marker sits in the top-left corner");
    // The 8x8 patch in the last corner of the file has straight alpha 128; no blending is active,
    // so the render target stores it unchanged.
    check(0.97, 0.97, {255, 255, 0, 128}, "alpha 128 patch");
}

HOLLOW_TEST(NonPowerOfTwoTexture_IsNotSkewedByRowPitchOrMipChain) {
    AssetHarness assets;
    const TextureHandle texture = RequireValue(assets.Manager().LoadTexture("Textures/hollow_npot.png"));
    RequireEqual(texture->Width(), 37u, "width");
    RequireEqual(texture->Height(), 21u, "height");
    RequireEqual(texture->MipLevels(), 6u, "37x21 has 6 mip levels");
    const ImageData reference = RequireValue(LoadImageFile(TestAssetsDirectory() / "Textures/hollow_npot.png"));
    const Quad quad;
    const CapturedFrame frame = DrawOne(MakeQuadMesh(Gpu().Renderer(), quad), MakeMaterial(texture, kPointClamp));
    RequireQuadMatchesImage(frame, quad, reference, TextureAddress::Clamp, 1, "hollow_npot.png");
}

// ---------------------------------------------------------------------------------------------
// Sampling: addressing, filtering, mip maps
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(AddressModes_WrapRepeatsTheTextureAndClampStretchesItsEdge) {
    AssetHarness assets;
    const TextureHandle texture = RequireValue(assets.Manager().LoadTexture("Textures/hollow_uvtest.png"));
    const ImageData reference = RequireValue(LoadImageFile(TestAssetsDirectory() / "Textures/hollow_uvtest.png"));
    Quad quad;
    quad.u0 = -0.5f;
    quad.v0 = -0.25f;
    quad.u1 = 2.5f;
    quad.v1 = 1.75f;
    const MeshHandle mesh = MakeQuadMesh(Gpu().Renderer(), quad);

    const CapturedFrame wrapped = DrawOne(mesh, MakeMaterial(texture, kPointWrap));
    RequireQuadMatchesImage(wrapped, quad, reference, TextureAddress::Wrap, 1, "Wrap");
    const CapturedFrame clamped = DrawOne(mesh, MakeMaterial(texture, kPointClamp));
    RequireQuadMatchesImage(clamped, quad, reference, TextureAddress::Clamp, 1, "Clamp");

    std::size_t differing = 0;
    for (std::size_t i = 0; i < wrapped.rgba.size(); i += 4) {
        if (wrapped.rgba[i] != clamped.rgba[i] || wrapped.rgba[i + 1] != clamped.rgba[i + 1]
                || wrapped.rgba[i + 2] != clamped.rgba[i + 2]) {
            ++differing;
        }
    }
    Require(differing > 20000, "Wrap and Clamp must render visibly different pictures");
}

HOLLOW_TEST(Filtering_PointIsHard_BilinearBlendsInLinearLight) {
    ImageData ramp = SolidImage(2, 1, {0, 0, 0, 255});
    ramp.pixels[4] = ramp.pixels[5] = ramp.pixels[6] = 255; // texel 1 is white
    const TextureHandle texture = Gpu().Renderer().CreateTexture(ramp, TextureOptions{ColorSpace::Srgb, false});
    const Quad quad;
    const MeshHandle mesh = MakeQuadMesh(Gpu().Renderer(), quad);

    const CapturedFrame point = DrawOne(mesh, MakeMaterial(texture, kPointClamp));
    RequirePixel(point, 399, 300, {0, 0, 0, 255}, 0, "point, left of the seam");
    RequirePixel(point, 400, 300, {255, 255, 255, 255}, 0, "point, right of the seam");

    for (const TextureFilter filter : {TextureFilter::Bilinear, TextureFilter::Trilinear, TextureFilter::Anisotropic}) {
        const CapturedFrame smooth = DrawOne(mesh, MakeMaterial(texture, {filter, TextureAddress::Clamp}));
        const std::string label = "filter " + std::to_string(static_cast<int>(filter));
        // Halfway between the two texel centres the blend is 50 % in *linear* light, which is
        // sRGB 188 - filtering sRGB-encoded values directly would give 128.
        RequirePixel(smooth, 399, 300, {188, 188, 188, 255}, 3, label + " centre");
        RequirePixel(smooth, 400, 300, {188, 188, 188, 255}, 3, label + " centre");
        RequirePixel(smooth, 250, 300, {0, 0, 0, 255}, 1, label + " clamped left of the first texel centre");
        RequirePixel(smooth, 550, 300, {255, 255, 255, 255}, 1, label + " clamped right of the last texel centre");
        int previous = -1;
        for (UINT x = 280; x < 520; ++x) {
            const int value = PixelAt(smooth, x, 300)[0];
            Require(value >= previous - 1, label + ": the transition is monotonic at x=" + std::to_string(x));
            previous = value;
        }
    }
}

HOLLOW_TEST(Mipmaps_MinifiedChessboardAveragesToTheLinearLightMean) {
    const ImageData chess = ChessImage(128);
    const TextureHandle mipped = Gpu().Renderer().CreateTexture(chess, TextureOptions{ColorSpace::Srgb, true});
    RequireEqual(mipped->MipLevels(), 8u, "128x128 has 8 levels");

    // 30x30 pixels for 128x128 texels: 4.27 texels per pixel, so level 2 is selected and every
    // level from 1 up holds the exact mean of black and white in linear light = sRGB 188.
    Quad quad;
    quad.left = -0.0375f;
    quad.right = 0.0375f;
    quad.top = 0.05f;
    quad.bottom = -0.05f;
    const PixelRect rect = FootprintOf(quad);
    RequireEqual(rect.Width(), 30u, "quad width in pixels");
    RequireEqual(rect.Height(), 30u, "quad height in pixels");
    const MeshHandle mesh = MakeQuadMesh(Gpu().Renderer(), quad);

    for (const TextureFilter filter : {TextureFilter::Point, TextureFilter::Bilinear, TextureFilter::Trilinear, TextureFilter::Anisotropic}) {
        const CapturedFrame frame = DrawOne(mesh, MakeMaterial(mipped, {filter, TextureAddress::Clamp}));
        for (UINT y = rect.y0 + 3; y < rect.y1 - 3; ++y) {
            for (UINT x = rect.x0 + 3; x < rect.x1 - 3; ++x) {
                RequirePixel(frame, x, y, {188, 188, 188, 255}, 3, "mip-mapped chessboard, filter "
                    + std::to_string(static_cast<int>(filter)));
            }
        }
    }

    // The same image without mips aliases: a point sampler returns individual black or white texels.
    const TextureHandle flat = Gpu().Renderer().CreateTexture(chess, TextureOptions{ColorSpace::Srgb, false});
    RequireEqual(flat->MipLevels(), 1u, "no mips requested");
    const CapturedFrame aliased = DrawOne(mesh, MakeMaterial(flat, kPointClamp));
    std::size_t black = 0;
    std::size_t white = 0;
    for (UINT y = rect.y0 + 3; y < rect.y1 - 3; ++y) {
        for (UINT x = rect.x0 + 3; x < rect.x1 - 3; ++x) {
            const Rgba pixel = PixelAt(aliased, x, y);
            if (Matches(pixel, {0, 0, 0, 255}, 0)) {
                ++black;
            } else if (Matches(pixel, {255, 255, 255, 255}, 0)) {
                ++white;
            } else {
                throw TestFailure("a single-level point-sampled chessboard produced " + Describe(pixel));
            }
        }
    }
    Require(black > 50 && white > 50, "the aliased chessboard shows both colors");
}

// ---------------------------------------------------------------------------------------------
// Color pipeline
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(ColorSpace_SrgbTexturesAreDecodedLinearTexturesAreTakenAsIs) {
    const TextureHandle srgb = Gpu().Renderer().CreateTexture(SolidImage(1, 1, {188, 188, 188, 255}),
        TextureOptions{ColorSpace::Srgb, false});
    const TextureHandle linear = Gpu().Renderer().CreateTexture(SolidImage(1, 1, {188, 188, 188, 255}),
        TextureOptions{ColorSpace::Linear, false});
    Require(srgb->GetColorSpace() == ColorSpace::Srgb && linear->GetColorSpace() == ColorSpace::Linear,
        "textures record their color space");

    // Authored sRGB 188 comes back as 188; the same bytes declared linear are brighter on screen.
    RequireNear(RenderFlat(MakeMaterial(srgb, kPointClamp))[0], 188, 1, "sRGB texture round trip");
    RequireNear(RenderFlat(MakeMaterial(linear, kPointClamp))[0], Encode8(188.0 / 255.0), 1,
        "linear texture is encoded once for display");
    Require(Encode8(188.0 / 255.0) > 215, "sanity: linear 188 is much brighter than sRGB 188");
}

HOLLOW_TEST(Unlit_VertexColorsReachTheScreenUnchanged) {
    const struct { std::array<float, 4> color; Rgba expected; int tolerance; } cases[] = {
        {{1.0f, 0.0f, 0.0f, 1.0f}, {255, 0, 0, 255}, 0},
        {{0.0f, 1.0f, 0.0f, 1.0f}, {0, 255, 0, 255}, 0},
        {{0.0f, 0.0f, 1.0f, 1.0f}, {0, 0, 255, 255}, 0},
        {{1.0f, 1.0f, 1.0f, 1.0f}, {255, 255, 255, 255}, 0},
        {{0.0f, 0.0f, 0.0f, 1.0f}, {0, 0, 0, 255}, 0},
        {{0.2f, 0.4f, 0.6f, 1.0f}, {51, 102, 153, 255}, 1},
        {{0.9f, 0.1f, 0.5f, 1.0f}, {230, 26, 128, 255}, 1},
        {{0.02f, 0.03f, 0.04f, 1.0f}, {5, 8, 10, 255}, 1},
    };
    for (const auto& c : cases) {
        const Rgba pixel = RenderFlat({}, c.color);
        Require(Matches(pixel, c.expected, c.tolerance), "vertex color " + Describe(c.expected)
            + " rendered as " + Describe(pixel));
    }
}

HOLLOW_TEST(Material_WithoutTexture_UsesWhiteAndMultipliesBaseColor) {
    const MaterialHandle plain = Gpu().Renderer().CreateMaterial({0.25f, 0.5f, 0.75f, 1.0f});
    Require(!plain->HasTexture(), "no albedo texture");
    const Rgba pixel = RenderFlat(plain);
    Require(Matches(pixel, {64, 128, 191, 255}, 1), "base color alone renders as authored: " + Describe(pixel));

    const Rgba vertexOnly = RenderFlat({}, {0.2f, 0.4f, 0.6f, 1.0f});
    Require(Matches(vertexOnly, {51, 102, 153, 255}, 1), "no material = vertex color: " + Describe(vertexOnly));
}

HOLLOW_TEST(Material_TextureBaseColorAndVertexColorMultiplyInLinearLight) {
    const struct {
        std::array<std::uint8_t, 4> texel;
        DirectX::XMFLOAT4 base;
        std::array<float, 4> vertex;
    } cases[] = {
        {{200, 100, 50, 255}, {1.0f, 1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f}},
        {{200, 100, 50, 255}, {0.5f, 1.0f, 0.25f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f}},
        {{255, 255, 255, 255}, {0.8f, 0.4f, 0.2f, 1.0f}, {0.5f, 0.5f, 0.5f, 1.0f}},
        {{10, 20, 30, 255}, {1.0f, 1.0f, 1.0f, 1.0f}, {1.0f, 0.5f, 0.0f, 1.0f}},
        {{180, 90, 240, 255}, {0.3f, 0.9f, 0.6f, 1.0f}, {0.7f, 0.2f, 1.0f, 1.0f}},
    };
    for (const auto& c : cases) {
        const TextureHandle texture = Gpu().Renderer().CreateTexture(SolidImage(1, 1, c.texel),
            TextureOptions{ColorSpace::Srgb, false});
        const Rgba pixel = RenderFlat(MakeMaterial(texture, kPointClamp, c.base), c.vertex);
        const std::array<float, 3> base{c.base.x, c.base.y, c.base.z};
        Rgba expected{};
        for (std::size_t channel = 0; channel < 3; ++channel) {
            expected[channel] = Encode8(Decode(static_cast<int>(c.texel[channel]))
                * Decode(base[channel]) * Decode(c.vertex[channel]));
        }
        expected[3] = 255;
        Require(Matches(pixel, expected, 1), "texel " + Describe({c.texel[0], c.texel[1], c.texel[2], c.texel[3]})
            + " x base x vertex rendered " + Describe(pixel) + ", expected " + Describe(expected));
    }
}

HOLLOW_TEST(Material_AlphaIsTheProductOfVertexBaseAndTextureAlpha) {
    const TextureHandle texture = Gpu().Renderer().CreateTexture(SolidImage(1, 1, {255, 255, 255, 64}),
        TextureOptions{ColorSpace::Srgb, false});
    const Rgba pixel = RenderFlat(MakeMaterial(texture, kPointClamp, {1.0f, 1.0f, 1.0f, 0.5f}), {1.0f, 1.0f, 1.0f, 0.5f});
    // 0.5 * 0.5 * 64/255 * 255 = 16; alpha is linear (never gamma-encoded).
    Require(Matches(pixel, {255, 255, 255, 16}, 1), "alpha product rendered " + Describe(pixel));
}

// ---------------------------------------------------------------------------------------------
// Sharing, lifetime, binding hygiene
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(OneTexture_ManyMaterials_OneGpuResourceAndIndependentTints) {
    AssetHarness assets;
    const TextureHandle texture = RequireValue(assets.Manager().LoadTexture("Textures/hollow_uvtest.png"));
    const std::string logBefore = Gpu().LogText();

    const std::array<DirectX::XMFLOAT4, 3> tints{{{1.0f, 1.0f, 1.0f, 1.0f}, {1.0f, 0.5f, 0.5f, 1.0f}, {0.5f, 0.5f, 1.0f, 1.0f}}};
    std::vector<MaterialHandle> materials;
    for (int i = 0; i < 12; ++i) {
        materials.push_back(MakeMaterial(texture, kPointClamp, tints[static_cast<std::size_t>(i) % tints.size()]));
    }
    Require(Gpu().LogText() == logBefore, "creating materials must not create GPU resources");
    for (const MaterialHandle& material : materials) {
        Require(material->AlbedoTexture() == texture, "every material shares the same texture object");
        Require(material->AlbedoTexture()->ResourceIdentity() == texture->ResourceIdentity(),
            "and therefore the same GPU resource");
    }
    Require(texture.use_count() >= 13, "the materials keep the texture alive");

    // Three quads side by side, three tints of the same texture, in one frame.
    std::array<RenderItem, 3> items;
    for (std::size_t i = 0; i < 3; ++i) {
        Quad quad;
        quad.left = -0.95f + 0.5f * static_cast<float>(i);
        quad.right = quad.left + 0.4f;
        items[i] = Item(MakeQuadMesh(Gpu().Renderer(), quad), materials[i]);
    }
    const CapturedFrame frame = Gpu().Capture(items);
    const Rgba expectedMarker[3] = {{255, 255, 255, 255}, {255, 128, 128, 255}, {128, 128, 255, 255}};
    for (std::size_t i = 0; i < 3; ++i) {
        const PixelRect rect = FootprintOf(Quad{-0.95f + 0.5f * static_cast<float>(i), 0.5f,
            -0.95f + 0.5f * static_cast<float>(i) + 0.4f, -0.5f});
        RequirePixel(frame, rect.x0 + rect.Width() / 8, rect.y0 + rect.Height() / 8, expectedMarker[i], 1,
            "white marker tinted by material " + std::to_string(i));
    }

    // Drawing many frames creates nothing on the GPU.
    const std::string logBeforeFrames = Gpu().LogText();
    for (int i = 0; i < 5; ++i) {
        (void)Gpu().Capture(items);
    }
    Require(Gpu().LogText() == logBeforeFrames, "rendering frames must not create GPU resources");
}

HOLLOW_TEST(Bindings_AreRestoredForEveryDrawCall_NoStaleTextureOrSampler) {
    ImageData ramp = SolidImage(2, 1, {255, 0, 0, 255});
    ramp.pixels[4] = 0; ramp.pixels[5] = 0; ramp.pixels[6] = 255; // texel 1 is blue
    const TextureHandle texture = Gpu().Renderer().CreateTexture(ramp, TextureOptions{ColorSpace::Srgb, false});

    // Five 128-pixel columns with 32-pixel gaps.
    const auto column = [](int index) {
        Quad quad;
        quad.left = -0.98f + 0.4f * static_cast<float>(index);
        quad.right = quad.left + 0.32f;
        return quad;
    };
    std::array<RenderItem, 5> items;
    items[0] = Item(MakeQuadMesh(Gpu().Renderer(), column(0)), MakeMaterial(texture, kPointClamp));
    // Same texture, different sampler: bilinear blends red and blue.
    items[1] = Item(MakeQuadMesh(Gpu().Renderer(), column(1)), MakeMaterial(texture, {TextureFilter::Bilinear, TextureAddress::Clamp}));
    // No material after textured draws: plain vertex color, not red/blue and not the last sampler.
    Quad plainQuad = column(2);
    plainQuad.color = {0.2f, 0.4f, 0.6f, 1.0f};
    items[2] = Item(MakeQuadMesh(Gpu().Renderer(), plainQuad));
    // A material without a texture must not show the previous texture.
    items[3] = Item(MakeQuadMesh(Gpu().Renderer(), column(3)), Gpu().Renderer().CreateMaterial({0.5f, 1.0f, 0.5f, 1.0f}));
    // Back to the first texture with a wrap sampler.
    items[4] = Item(MakeQuadMesh(Gpu().Renderer(), column(4)), MakeMaterial(texture, kPointWrap));

    const CapturedFrame frame = Gpu().Capture(items);
    const auto centerOf = [](const Quad& quad) {
        const PixelRect rect = FootprintOf(quad);
        return std::pair<UINT, UINT>{rect.x0 + rect.Width() / 2, rect.y0 + rect.Height() / 2};
    };
    const auto leftOf = [](const Quad& quad) {
        const PixelRect rect = FootprintOf(quad);
        return std::pair<UINT, UINT>{rect.x0 + rect.Width() / 4, rect.y0 + rect.Height() / 2};
    };
    const auto rightOf = [](const Quad& quad) {
        const PixelRect rect = FootprintOf(quad);
        return std::pair<UINT, UINT>{rect.x0 + 3 * rect.Width() / 4, rect.y0 + rect.Height() / 2};
    };
    RequirePixel(frame, leftOf(column(0)).first, leftOf(column(0)).second, {255, 0, 0, 255}, 0, "point, left texel");
    RequirePixel(frame, rightOf(column(0)).first, rightOf(column(0)).second, {0, 0, 255, 255}, 0, "point, right texel");
    const Rgba blend = PixelAt(frame, centerOf(column(1)).first, centerOf(column(1)).second);
    Require(blend[0] > 120 && blend[2] > 120 && blend[0] < 230 && blend[2] < 230 && blend[1] == 0,
        "bilinear column blends red and blue (got " + Describe(blend) + ")");
    RequirePixel(frame, centerOf(column(2)).first, centerOf(column(2)).second, {51, 102, 153, 255}, 1, "no material after textures");
    RequirePixel(frame, centerOf(column(3)).first, centerOf(column(3)).second, {128, 255, 128, 255}, 1, "untextured material after a textured one");
    RequirePixel(frame, leftOf(column(4)).first, leftOf(column(4)).second, {255, 0, 0, 255}, 0, "texture and sampler are rebound per draw");
}

HOLLOW_TEST(TextureHandle_KeepsGpuDataAliveForMaterialsAndDrawsAfterTheCallerLetsGo) {
    AssetHarness assets;
    MaterialHandle material;
    {
        const TextureHandle texture = RequireValue(assets.Manager().LoadTexture("Textures/hollow_uvtest.png"));
        material = MakeMaterial(texture, kPointClamp);
        RequireEqual(assets.Manager().LiveTextureCount(), std::size_t{1}, "texture is alive");
    }
    RequireEqual(assets.Manager().LiveTextureCount(), std::size_t{1}, "the material alone keeps the texture alive");
    const Quad quad;
    const CapturedFrame frame = DrawOne(MakeQuadMesh(Gpu().Renderer(), quad), material);
    RequirePixel(frame, 300, 225, {255, 0, 0, 255}, 1, "texture still renders after the caller's handle is gone");
    material.reset();
    RequireEqual(assets.Manager().LiveTextureCount(), std::size_t{0}, "texture released with its last user");
}

// ---------------------------------------------------------------------------------------------
// Fallback texture
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(FallbackTexture_IsTheDocumentedMagentaBlackChecker) {
    const TextureHandle& fallback = Gpu().Renderer().FallbackTexture();
    Require(fallback != nullptr && fallback->IsValid(), "fallback texture exists");
    RequireEqual(fallback->Width(), 16u, "fallback width");
    RequireEqual(fallback->Height(), 16u, "fallback height");

    const Quad quad;
    const CapturedFrame frame = DrawOne(MakeQuadMesh(Gpu().Renderer(), quad), MakeMaterial(fallback, kPointClamp));
    RequirePixel(frame, 300, 225, {255, 0, 255, 255}, 0, "top-left cell is magenta");
    RequirePixel(frame, 500, 225, {0, 0, 0, 255}, 0, "top-right cell is black");
    RequirePixel(frame, 300, 375, {0, 0, 0, 255}, 0, "bottom-left cell is black");
    RequirePixel(frame, 500, 375, {255, 0, 255, 255}, 0, "bottom-right cell is magenta");
}

// ---------------------------------------------------------------------------------------------
// AssetManager
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(AssetManager_ShareOneTextureAcrossEverySpellingOfAPath) {
    AssetHarness assets;
    const TextureHandle a = RequireValue(assets.Manager().LoadTexture("Textures/hollow_uvtest.png"));
    const TextureHandle b = RequireValue(assets.Manager().LoadTexture("textures\\HOLLOW_UVTEST.PNG"));
    const TextureHandle c = RequireValue(assets.Manager().LoadTexture("./Textures/../Textures/./hollow_uvtest.png"));
    Require(a == b && b == c, "different spellings of one file are one cached texture");
    RequireEqual(assets.Manager().LiveTextureCount(), std::size_t{1}, "one live texture");
    RequireEqual(CountOccurrences(assets.Log(), "Texture loaded:"), std::size_t{1}, "decoded and uploaded once");
    const TextureHandle other = RequireValue(assets.Manager().LoadTexture("Textures/hollow_crate.png"));
    Require(other != a, "another file is another texture");
    RequireEqual(assets.Manager().LiveTextureCount(), std::size_t{2}, "two live textures");
}

HOLLOW_TEST(AssetManager_CachesPerLoadOptions) {
    AssetHarness assets;
    const TextureHandle defaults = RequireValue(assets.Manager().LoadTexture("Textures/hollow_uvtest.png"));
    const TextureHandle explicitSame = RequireValue(assets.Manager().LoadTexture("Textures/hollow_uvtest.png", TextureOptions{ColorSpace::Srgb, true}));
    const TextureHandle linear = RequireValue(assets.Manager().LoadTexture("Textures/hollow_uvtest.png", TextureOptions{ColorSpace::Linear, true}));
    const TextureHandle noMips = RequireValue(assets.Manager().LoadTexture("Textures/hollow_uvtest.png", TextureOptions{ColorSpace::Srgb, false}));
    Require(defaults == explicitSame, "default options are sRGB with mips");
    Require(defaults != linear && defaults != noMips && linear != noMips, "options produce distinct textures");
    Require(defaults->ResourceIdentity() != linear->ResourceIdentity(), "distinct GPU resources");
    RequireEqual(defaults->MipLevels(), 7u, "64x64 -> 7 levels");
    RequireEqual(noMips->MipLevels(), 1u, "no mips");
    Require(defaults->GetColorSpace() == ColorSpace::Srgb && linear->GetColorSpace() == ColorSpace::Linear,
        "color space recorded");
}

HOLLOW_TEST(AssetManager_ReleasesTexturesWhenTheLastHandleIsDropped) {
    AssetHarness assets;
    std::weak_ptr<const Texture> watcher;
    {
        const TextureHandle texture = RequireValue(assets.Manager().LoadTexture("Textures/hollow_uvtest.png"));
        watcher = texture;
        RequireEqual(assets.Manager().LiveTextureCount(), std::size_t{1}, "alive while held");
    }
    Require(watcher.expired(), "the GPU texture is destroyed with its last handle");
    RequireEqual(assets.Manager().LiveTextureCount(), std::size_t{0}, "no live textures");
    RequireEqual(assets.Manager().PruneReleasedAssets(), std::size_t{1}, "one stale cache entry pruned");
    RequireEqual(assets.Manager().PruneReleasedAssets(), std::size_t{0}, "nothing left to prune");
    const TextureHandle again = RequireValue(assets.Manager().LoadTexture("Textures/hollow_uvtest.png"));
    Require(again && again->IsValid(), "an asset can be loaded again after release");
    RequireEqual(CountOccurrences(assets.Log(), "Texture loaded:"), std::size_t{2}, "reloaded from disk");
}

HOLLOW_TEST(AssetManager_MissingFile_IsReportedOnceAndReplacedByTheVisibleFallback) {
    AssetHarness assets;
    for (int attempt = 0; attempt < 3; ++attempt) {
        RequireError(assets.Manager().LoadTexture("Textures/does_not_exist.png"), ErrorCode::NotFound, "does_not_exist.png");
    }
    RequireEqual(CountOccurrences(assets.Log(), "Asset load failed"), std::size_t{1},
        "a repeated failure is written to the log once, not every frame");
    Require(assets.Log().find("does_not_exist.png") != std::string::npos, "the log names the file");

    const TextureHandle fallback = assets.Manager().LoadTextureOrFallback("Textures/does_not_exist.png");
    Require(fallback == Gpu().Renderer().FallbackTexture(), "LoadTextureOrFallback returns the engine's checker");
    const CapturedFrame frame = DrawOne(MakeQuadMesh(Gpu().Renderer(), Quad{}), MakeMaterial(fallback, kPointClamp));
    RequirePixel(frame, 300, 225, {255, 0, 255, 255}, 0, "a missing texture is magenta on screen");
    RequireEqual(CountOccurrences(assets.Log(), "Asset load failed"), std::size_t{1}, "still reported once");
    RequireEqual(assets.Manager().LiveTextureCount(), std::size_t{0}, "failures are not cached as textures");
}

HOLLOW_TEST(AssetManager_CorruptUnsupportedAndDirectoryAssetsFailRecoverably) {
    TempDirectory temp;
    const std::string png = ReadFile(TestAssetsDirectory() / "Textures/hollow_ground.png");
    temp.Write("Textures/garbage.png", "this is certainly not a PNG file\n");
    temp.Write("Textures/truncated.png", png.substr(0, png.size() / 2));
    temp.Write("Textures/empty.png", "");
    temp.Write("Textures/animated.gif", kTinyGif);
    temp.Write("Textures/folder.png/placeholder.txt", "a directory that looks like a texture");
    AssetHarness assets(temp.Path());

    RequireRejected(assets.Manager().LoadTexture("Textures/garbage.png"), "garbage.png");
    RequireRejected(assets.Manager().LoadTexture("Textures/truncated.png"), "truncated.png");
    RequireRejected(assets.Manager().LoadTexture("Textures/empty.png"), "empty.png");
    RequireRejected(assets.Manager().LoadTexture("Textures/animated.gif"), "animated.gif");
    Require(!assets.Manager().LoadTexture("Textures/folder.png").HasValue(), "a directory is not a texture");
    RequireEqual(CountOccurrences(assets.Log(), "Asset load failed"), std::size_t{5}, "each distinct failure is logged once");

    // Every failure still yields something drawable.
    for (const char* name : {"garbage.png", "truncated.png", "empty.png", "animated.gif"}) {
        Require(assets.Manager().LoadTextureOrFallback(std::string("Textures/") + name)
            == Gpu().Renderer().FallbackTexture(), std::string(name) + " falls back");
    }

    // The failure is not sticky: once the file is fixed it loads, and nothing about the broken
    // attempt leaked into the cache.
    temp.Write("Textures/garbage.png", png);
    const TextureHandle repaired = RequireValue(assets.Manager().LoadTexture("Textures/garbage.png"));
    RequireEqual(repaired->Width(), 128u, "repaired file decodes");
    RequireEqual(assets.Manager().LiveTextureCount(), std::size_t{1}, "only the repaired texture is alive");
}

HOLLOW_TEST(AssetManager_WithoutAssetRoot_FailsEveryLoadWithAClearMessage) {
    std::ostringstream log;
    Logger logger(log);
    AssetManager manager(logger, Gpu().Renderer(), std::nullopt);
    Require(!manager.HasAssetRoot() && manager.Resolver() == nullptr, "no asset root");
    RequireError(manager.LoadTexture("Textures/hollow_uvtest.png"), ErrorCode::NotFound, "no asset root");
    Require(manager.LoadTextureOrFallback("Textures/hollow_uvtest.png") == Gpu().Renderer().FallbackTexture(),
        "falls back instead of searching elsewhere");
    RequireError(manager.LoadTexture("../outside.png"), ErrorCode::InvalidArgument, "outside.png");
}

HOLLOW_TEST(AssetManager_RejectsPathsThatEscapeOrAreMalformed) {
    AssetHarness assets;
    const char* invalid[] = {"", "   ", "../hollow_uvtest.png", "Textures/../../x.png", "/etc/passwd.png",
        "C:/Windows/x.png", "\\\\server\\share\\x.png", "Textures/bad|name.png", "Textures/what?.png",
        "Textures/trailing.", "Textures/space ", "Textures/colon:stream.png", ".", ".."};
    for (const char* path : invalid) {
        auto result = assets.Manager().LoadTexture(path);
        Require(!result.HasValue(), std::string("'") + path + "' must be rejected");
        Require(result.GetError().code == ErrorCode::InvalidArgument,
            std::string("'") + path + "' is an invalid argument, not a missing file: " + result.GetError().Describe());
        Require(assets.Manager().LoadTextureOrFallback(path) == Gpu().Renderer().FallbackTexture(),
            std::string("'") + path + "' falls back");
    }
    Require(!assets.Manager().LoadTexture("Textures").HasValue(), "a directory is not a texture");
}

// ---------------------------------------------------------------------------------------------
// Renderer input validation
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(Renderer_ValidatesMaterialsTexturesAndImages) {
    D3D11Renderer& renderer = Gpu().Renderer();
    constexpr float nan = std::numeric_limits<float>::quiet_NaN();
    constexpr float inf = std::numeric_limits<float>::infinity();
    for (const DirectX::XMFLOAT4& bad : {DirectX::XMFLOAT4{-0.1f, 1, 1, 1}, DirectX::XMFLOAT4{1, nan, 1, 1},
            DirectX::XMFLOAT4{1, 1, inf, 1}, DirectX::XMFLOAT4{1, 1, 1, -1}}) {
        RequireThrows<std::invalid_argument>([&] { (void)renderer.CreateMaterial(bad); }, "invalid base color");
    }
    RequireThrows<std::invalid_argument>([&] {
        (void)renderer.CreateMaterial(kWhite, {}, TextureSampling{static_cast<TextureFilter>(9), TextureAddress::Wrap});
    }, "invalid filter");
    RequireThrows<std::invalid_argument>([&] {
        (void)renderer.CreateMaterial(kWhite, {}, TextureSampling{TextureFilter::Point, static_cast<TextureAddress>(5)});
    }, "invalid address mode");

    ImageData empty;
    RequireThrows<std::invalid_argument>([&] { (void)renderer.CreateTexture(empty); }, "empty image");
    ImageData wrongSize = SolidImage(4, 4, {1, 2, 3, 4});
    wrongSize.pixels.pop_back();
    RequireThrows<std::invalid_argument>([&] { (void)renderer.CreateTexture(wrongSize); }, "pixel buffer too small");
    ImageData tooLarge;
    tooLarge.width = kMaxImageDimension + 1;
    tooLarge.height = 1;
    tooLarge.pixels.resize(static_cast<std::size_t>(tooLarge.width) * 4);
    RequireThrows<std::invalid_argument>([&] { (void)renderer.CreateTexture(tooLarge); }, "dimension above the limit");
    RequireThrows<std::invalid_argument>([&] {
        (void)renderer.CreateTexture(SolidImage(2, 2, {1, 2, 3, 4}), TextureOptions{static_cast<ColorSpace>(7), true});
    }, "invalid color space");

    // A texture or material from another device is refused instead of crashing the driver.
    WindowConfig config;
    config.title = "Hollow Engine second device";
    config.width = 320;
    config.height = 240;
    Window secondWindow(Gpu().GetLogger(), config);
    D3D11Renderer secondRenderer(Gpu().GetLogger(), secondWindow.Handle());
    const TextureHandle foreignTexture = secondRenderer.CreateSolidTexture({255, 0, 0, 255});
    RequireThrows<std::invalid_argument>([&] { (void)renderer.CreateMaterial(kWhite, foreignTexture); },
        "texture from another device");
    const MaterialHandle foreignMaterial = secondRenderer.CreateMaterial(kWhite, foreignTexture);
    const MeshHandle localMesh = MakeQuadMesh(renderer, Quad{});
    const std::array<RenderItem, 1> items{{Item(localMesh, foreignMaterial)}};
    RequireThrows<std::invalid_argument>([&] { (void)Gpu().Capture(items); }, "material from another device");
}

// ---------------------------------------------------------------------------------------------
// The production cube
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(ProductionCube_EveryFaceShowsTheTextureUprightAndUnmirrored) {
    AssetHarness assets;
    D3D11Renderer& renderer = Gpu().Renderer();
    const TextureHandle texture = RequireValue(assets.Manager().LoadTexture("Textures/hollow_uvtest.png"));
    const ImageData reference = RequireValue(LoadImageFile(TestAssetsDirectory() / "Textures/hollow_uvtest.png"));
    const MaterialHandle material = MakeMaterial(texture, kPointClamp);

    auto vertices = hollow::game::CubeVertices;
    for (ColoredVertex& vertex : vertices) {
        vertex.color = {1.0f, 1.0f, 1.0f, 1.0f}; // the production faces are tinted; test the texture itself
    }
    const MeshHandle cube = renderer.CreateMesh(renderer.CreateVertexBuffer(vertices),
        renderer.CreateIndexBuffer(hollow::game::CubeIndices));

    using namespace DirectX;
    FrameMatrices frame;
    XMStoreFloat4x4(&frame.view, XMMatrixTranslation(0.0f, 0.0f, 3.0f));
    XMStoreFloat4x4(&frame.projection, XMMatrixPerspectiveFovLH(XM_PI / 3.0f,
        static_cast<float>(kTargetWidth) / static_cast<float>(kTargetHeight), 0.1f, 100.0f));
    const XMMATRIX viewProjection = XMLoadFloat4x4(&frame.view) * XMLoadFloat4x4(&frame.projection);

    // Turn each face toward the camera in turn (rotations about Y and X), then probe four points
    // inside the four texture quadrants: the pixel at the projected position of the face point
    // with texture coordinate (u, v) must show texel (u, v).
    const XMMATRIX rotations[6] = {XMMatrixIdentity(), XMMatrixRotationY(XM_PIDIV2), XMMatrixRotationY(XM_PI),
        XMMatrixRotationY(-XM_PIDIV2), XMMatrixRotationX(XM_PIDIV2), XMMatrixRotationX(-XM_PIDIV2)};
    std::array<int, 6> verified{};
    for (const XMMATRIX& rotation : rotations) {
        RenderItem item = Item(cube, material);
        XMStoreFloat4x4(&item.world, rotation);
        const std::array<RenderItem, 1> items{{item}};
        const CapturedFrame captured = Gpu().Capture(items, frame);

        for (std::size_t face = 0; face < 6; ++face) {
            const ColoredVertex* corners = &vertices[face * 4];
            const auto position = [&](std::size_t i) {
                return XMVectorSet(corners[i].position[0], corners[i].position[1], corners[i].position[2], 1.0f);
            };
            // Corners are listed clockwise seen from outside, which makes this cross product the
            // outward normal. A face is frontal when its rotated outward normal points at the
            // camera, which looks down +Z.
            const XMVECTOR normal = XMVector3Normalize(XMVector3TransformNormal(
                XMVector3Cross(XMVectorSubtract(position(1), position(0)),
                    XMVectorSubtract(position(2), position(1))), rotation));
            if (XMVectorGetZ(normal) > -0.99f) {
                continue;
            }
            ++verified[face];
            const XMVECTOR topLeft = position(0);
            const XMVECTOR acrossU = XMVectorSubtract(position(1), topLeft);
            const XMVECTOR acrossV = XMVectorSubtract(position(3), topLeft);
            for (const auto& [u, v] : std::array<std::array<double, 2>, 4>{{{0.25, 0.25}, {0.75, 0.25}, {0.25, 0.75}, {0.6, 0.6}}}) {
                const XMVECTOR local = XMVectorAdd(topLeft, XMVectorAdd(
                    XMVectorScale(acrossU, static_cast<float>(u)), XMVectorScale(acrossV, static_cast<float>(v))));
                const XMVECTOR ndc = XMVector3TransformCoord(XMVector3TransformCoord(local, rotation), viewProjection);
                const UINT x = static_cast<UINT>((XMVectorGetX(ndc) + 1.0f) * 0.5f * static_cast<float>(kTargetWidth));
                const UINT y = static_cast<UINT>((1.0f - XMVectorGetY(ndc)) * 0.5f * static_cast<float>(kTargetHeight));
                const Rgba expected = TexelOf(reference, static_cast<std::int64_t>(u * reference.width),
                    static_cast<std::int64_t>(v * reference.height));
                RequirePixel(captured, x, y, expected, 2, "cube face " + std::to_string(face)
                    + " texture point (" + std::to_string(u) + "," + std::to_string(v) + ")");
            }
        }
    }
    for (std::size_t face = 0; face < 6; ++face) {
        RequireEqual(verified[face], 1, "face " + std::to_string(face) + " was frontal exactly once");
    }
}

int main(int argc, char* argv[]) {
    return RunGpuSuite("HollowTextureRenderTests", argc, argv);
}
