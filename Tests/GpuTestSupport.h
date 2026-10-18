#pragma once

// Shared plumbing of the GPU test suites: one window + Direct3D 11 renderer per process, exact
// pixel readback of the renderer's real render target, and helpers to build screen-aligned quads
// whose pixel footprint is known exactly (so a test can predict every pixel on the CPU).

#include "Engine/Core/Logger.h"
#include "Engine/Core/SdlContext.h"
#include "Engine/Core/Window.h"
#include "Engine/Renderer/D3D11Renderer.h"

#include "RendererTestAccess.h"
#include "TestSupport.h"

#include <SDL3/SDL.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <source_location>
#include <span>
#include <sstream>
#include <string>
#include <string_view>

namespace hollow::test {

using Rgba = std::array<int, 4>;

inline constexpr UINT kTargetWidth = 800;
inline constexpr UINT kTargetHeight = 600;
// The clear color of every GPU test frame, and the 8-bit pixel it produces.
inline constexpr std::array<float, 4> kClearColor{0.18f, 0.28f, 0.38f, 1.0f};
inline constexpr Rgba kClearPixel{46, 71, 97, 255};

inline Rgba PixelAt(const CapturedFrame& frame, UINT x, UINT y) {
    Require(x < frame.width && y < frame.height, "pixel lies inside the capture");
    const std::size_t offset = (static_cast<std::size_t>(y) * frame.width + x) * 4;
    return {frame.rgba[offset], frame.rgba[offset + 1], frame.rgba[offset + 2], frame.rgba[offset + 3]};
}

inline std::string Describe(const Rgba& pixel) {
    return "(" + std::to_string(pixel[0]) + "," + std::to_string(pixel[1]) + ","
        + std::to_string(pixel[2]) + "," + std::to_string(pixel[3]) + ")";
}

inline bool Matches(const Rgba& actual, const Rgba& expected, int tolerance) noexcept {
    for (std::size_t channel = 0; channel < 4; ++channel) {
        if (std::abs(actual[channel] - expected[channel]) > tolerance) {
            return false;
        }
    }
    return true;
}

inline void RequirePixel(const CapturedFrame& frame, UINT x, UINT y, const Rgba& expected,
        int tolerance, std::string_view label,
        std::source_location location = std::source_location::current()) {
    const Rgba actual = PixelAt(frame, x, y);
    if (!Matches(actual, expected, tolerance)) {
        throw TestFailure(detail::Where(location) + ": " + std::string(label) + ": pixel ("
            + std::to_string(x) + "," + std::to_string(y) + ") is " + Describe(actual)
            + ", expected " + Describe(expected) + " +/- " + std::to_string(tolerance));
    }
}

// Axis-aligned quad in normalized device coordinates (identity view/projection), drawn as an
// indexed pair of clockwise (front-facing) triangles. `u0,v0` belong to the top-left corner and
// `u1,v1` to the bottom-right one, so the default maps a texture upright and unmirrored.
// With identity matrices the camera sits at the origin looking along +Z, so the front face points
// back at it: the default normal is (0, 0, -1). Lighting tests override `normal`.
struct Quad {
    float left = -0.5f;
    float top = 0.5f;
    float right = 0.5f;
    float bottom = -0.5f;
    float depth = 0.5f;
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 1.0f;
    float v1 = 1.0f;
    std::array<float, 4> color{1.0f, 1.0f, 1.0f, 1.0f};
    std::array<float, 3> normal{0.0f, 0.0f, -1.0f};
};

inline std::array<ColoredVertex, 4> QuadVertices(const Quad& quad) {
    return {{
        {{quad.left, quad.top, quad.depth}, quad.color, {quad.u0, quad.v0}, quad.normal},
        {{quad.right, quad.top, quad.depth}, quad.color, {quad.u1, quad.v0}, quad.normal},
        {{quad.right, quad.bottom, quad.depth}, quad.color, {quad.u1, quad.v1}, quad.normal},
        {{quad.left, quad.bottom, quad.depth}, quad.color, {quad.u0, quad.v1}, quad.normal},
    }};
}

inline MeshHandle MakeQuadMesh(D3D11Renderer& renderer, const Quad& quad) {
    static constexpr std::array<std::uint32_t, 6> indices{0, 1, 2, 0, 2, 3};
    const auto vertices = QuadVertices(quad);
    return renderer.CreateMesh(renderer.CreateVertexBuffer(vertices), renderer.CreateIndexBuffer(indices));
}

// Pixels covered by a quad, [x0, x1) x [y0, y1). Quads used by the tests have edges on pixel
// boundaries of the 800x600 target, so coverage is exact and independent of the fill rule.
struct PixelRect {
    UINT x0 = 0;
    UINT y0 = 0;
    UINT x1 = 0;
    UINT y1 = 0;
    [[nodiscard]] UINT Width() const noexcept { return x1 - x0; }
    [[nodiscard]] UINT Height() const noexcept { return y1 - y0; }
};

inline PixelRect FootprintOf(const Quad& quad, UINT targetWidth = kTargetWidth,
        UINT targetHeight = kTargetHeight) {
    const auto toPixelX = [&](float ndc) { return static_cast<UINT>(std::lround((ndc + 1.0f) * 0.5f * static_cast<float>(targetWidth))); };
    const auto toPixelY = [&](float ndc) { return static_cast<UINT>(std::lround((1.0f - ndc) * 0.5f * static_cast<float>(targetHeight))); };
    return {toPixelX(quad.left), toPixelY(quad.top), toPixelX(quad.right), toPixelY(quad.bottom)};
}

// The texture coordinate the rasterizer interpolates at the center of pixel (x, y).
struct Uv {
    double u;
    double v;
};

inline Uv UvAtPixel(const Quad& quad, const PixelRect& rect, UINT x, UINT y) {
    const double s = (static_cast<double>(x) + 0.5 - rect.x0) / rect.Width();
    const double t = (static_cast<double>(y) + 0.5 - rect.y0) / rect.Height();
    return {quad.u0 + s * (quad.u1 - quad.u0), quad.v0 + t * (quad.v1 - quad.v0)};
}

// One window and renderer shared by all cases of a GPU suite: creating a Direct3D device per
// case would dominate the run time without testing anything more.
class GpuContext {
public:
    GpuContext()
        : logger_(log_), sdl_(logger_), window_(logger_, MakeConfig()),
          renderer_(logger_, window_.Handle()) {
        SDL_RaiseWindow(window_.Handle());
    }

    GpuContext(const GpuContext&) = delete;
    GpuContext& operator=(const GpuContext&) = delete;

    [[nodiscard]] D3D11Renderer& Renderer() noexcept { return renderer_; }
    [[nodiscard]] Logger& GetLogger() noexcept { return logger_; }
    [[nodiscard]] SDL_Window* WindowHandle() const noexcept { return window_.Handle(); }
    [[nodiscard]] std::string LogText() const { return log_.str(); }

    // Draws through the production path and reads the actual GPU render target back.
    CapturedFrame Capture(std::span<const RenderItem> items, const FrameMatrices& frame = {},
            const FrameLighting& lighting = {}) {
        CapturedFrame captured = RendererTestAccess::Capture(renderer_, kClearColor, items, frame, lighting);
        Require(captured.width == kTargetWidth && captured.height == kTargetHeight,
            "the render target is " + std::to_string(captured.width) + "x"
            + std::to_string(captured.height) + " but the tests assume "
            + std::to_string(kTargetWidth) + "x" + std::to_string(kTargetHeight));
        return captured;
    }

private:
    static WindowConfig MakeConfig() {
        WindowConfig config;
        config.title = "Hollow Engine GPU test";
        config.width = static_cast<int>(kTargetWidth);
        config.height = static_cast<int>(kTargetHeight);
        return config;
    }

    std::ostringstream log_;
    Logger logger_;
    SdlContext sdl_;
    Window window_;
    D3D11Renderer renderer_;
};

inline GpuContext*& CurrentGpuContext() noexcept {
    static GpuContext* current = nullptr;
    return current;
}

inline GpuContext& Gpu() {
    if (CurrentGpuContext() == nullptr) {
        throw TestFailure("the GPU test context has not been created");
    }
    return *CurrentGpuContext();
}

// Makes `context` the one Gpu() returns for the lifetime of this object.
class GpuContextScope {
public:
    explicit GpuContextScope(GpuContext& context) noexcept { CurrentGpuContext() = &context; }
    ~GpuContextScope() { CurrentGpuContext() = nullptr; }
    GpuContextScope(const GpuContextScope&) = delete;
    GpuContextScope& operator=(const GpuContextScope&) = delete;
};

// Runs a GPU suite: creates the shared window/renderer, then all registered cases. A machine
// without a usable Direct3D 11 device fails loudly (it is never reported as a pass).
inline int RunGpuSuite(const char* suite, int argc, char** argv) {
    try {
        GpuContext context;
        GpuContextScope scope(context);
        return RunAll(suite, argc, argv);
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << suite << ": cannot create the window/Direct3D 11 renderer: "
                  << error.what() << '\n';
        return EXIT_FAILURE;
    }
}

} // namespace hollow::test
