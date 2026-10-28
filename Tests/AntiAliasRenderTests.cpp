#include "GpuTestSupport.h"

#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

using namespace hollow;
using namespace hollow::test;

namespace {

constexpr std::array<float, 4> kBlack{0, 0, 0, 1};

RenderItem DiagonalTriangle(D3D11Renderer& renderer) {
    constexpr std::array<float, 4> color{1, 1, 1, 0.37f};
    const std::array<ColoredVertex, 3> vertices{{
        {{-0.82f, 0.75f, 0.5f}, color, {0, 0}, {0, 0, -1}},
        {{0.86f, -0.14f, 0.5f}, color, {1, 0}, {0, 0, -1}},
        {{-0.70f, -0.86f, 0.5f}, color, {0, 1}, {0, 0, -1}},
    }};
    RenderItem item;
    item.mesh = renderer.CreateMesh(renderer.CreateVertexBuffer(vertices));
    return item;
}

CapturedFrame Draw(D3D11Renderer& renderer, const RenderItem& item, bool antiAliasing,
        float exposure = 0, float contrast = 1) {
    PostProcessSettings settings;
    settings.enabled = true;
    settings.exposure = exposure;
    settings.contrast = contrast;
    settings.antiAliasing = antiAliasing;
    RequireOk(renderer.SetPostProcess(settings));
    return RendererTestAccess::Capture(renderer, kBlack, std::span(&item, 1));
}

void CheckSmoothedEdges(const CapturedFrame& direct, const CapturedFrame& filtered) {
    Require(direct.width == filtered.width && direct.height == filtered.height, "FXAA preserves target dimensions");
    std::size_t intermediatePixels = 0;
    for (UINT y = 0; y < direct.height; ++y) {
        for (UINT x = 0; x < direct.width; ++x) {
            const auto before = PixelAt(direct, x, y);
            const auto after = PixelAt(filtered, x, y);
            Require(before[0] <= 1 || before[0] >= 254, "unfiltered triangle has binary raster coverage");
            Require(std::abs(after[3] - before[3]) <= 1, "FXAA retains the unfiltered center alpha");
            if (after[0] > 3 && after[0] < 252) {
                ++intermediatePixels;
            }
        }
    }
    Require(intermediatePixels > static_cast<std::size_t>(direct.height) / 3,
        "FXAA produces intermediate coverage along the diagonal silhouette");
    Require(intermediatePixels < static_cast<std::size_t>(direct.width) * direct.height / 16,
        "the filter changes an edge band instead of blurring the image");
    RequirePixel(filtered, 0, 0, PixelAt(direct, 0, 0), 0, "uniform background is unchanged");
    RequirePixel(filtered, direct.width / 3, direct.height / 2,
        PixelAt(direct, direct.width / 3, direct.height / 2), 0, "uniform triangle interior is unchanged");
}

} // namespace

HOLLOW_TEST(AntiAliasingIsOptInAndDisabledPathPreservesEveryPixel) {
    auto& renderer = Gpu().Renderer();
    Require(!PostProcessSettings{}.antiAliasing, "anti-aliasing defaults off for existing callers");
    const auto item = DiagonalTriangle(renderer);
    RequireOk(renderer.SetPostProcess({false, 0, 1}));
    const auto direct = RendererTestAccess::Capture(renderer, kBlack, std::span(&item, 1));
    const auto disabled = Draw(renderer, item, false);
    Require(direct.rgba == disabled.rgba, "identity processing with FXAA disabled retains exact old pixels");
    RequireOk(renderer.SetPostProcess({}));
}

HOLLOW_TEST(AntiAliasingSmoothsDiagonalEdgesAndPreservesUniformRegionsAndAlpha) {
    auto& renderer = Gpu().Renderer();
    const auto item = DiagonalTriangle(renderer);
    const auto direct = Draw(renderer, item, false);
    const auto filtered = Draw(renderer, item, true);
    CheckSmoothedEdges(direct, filtered);
    RequireOk(renderer.SetPostProcess({}));
}

HOLLOW_TEST(AntiAliasingRetainsExposureAndContrastAfterFiltering) {
    auto& renderer = Gpu().Renderer();
    const auto item = DiagonalTriangle(renderer);
    const auto filtered = Draw(renderer, item, true);
    const auto adjusted = Draw(renderer, item, true, -0.5f, 1.2f);
    for (UINT y = 0; y < filtered.height; ++y) {
        for (UINT x = 0; x < filtered.width; ++x) {
            auto expected = PixelAt(filtered, x, y);
            for (std::size_t channel = 0; channel < 3; ++channel) {
                const double value = static_cast<double>(expected[channel]) / 255.0;
                expected[channel] = static_cast<int>(std::lround(std::clamp(
                    (value * std::exp2(-0.5) - 0.5) * 1.2 + 0.5, 0.0, 1.0) * 255));
            }
            RequirePixel(adjusted, x, y, expected, 2, "tone controls apply after edge filtering and preserve alpha");
        }
    }
    RequireOk(renderer.SetPostProcess({}));
}

HOLLOW_TEST(AntiAliasingUsesResizedTexelsWithoutDebugWarnings) {
    auto& renderer = Gpu().Renderer();
    const auto item = DiagonalTriangle(renderer);
    bool debugLayerPresent = false;
    static_cast<void>(RendererTestAccess::TakeDebugMessages(renderer, debugLayerPresent));
    for (const auto size : {std::array<UINT, 2>{317, 239}, std::array<UINT, 2>{683, 293}}) {
        RendererTestAccess::Resize(renderer, size[0], size[1]);
        const auto direct = Draw(renderer, item, false);
        const auto filtered = Draw(renderer, item, true);
        Require(filtered.width == size[0] && filtered.height == size[1], "FXAA uses the resized viewport");
        CheckSmoothedEdges(direct, filtered);
    }
    RequireOk(renderer.SetPostProcess({}));
    RendererTestAccess::Resize(renderer, kTargetWidth, kTargetHeight);
    const auto messages = RendererTestAccess::TakeDebugMessages(renderer, debugLayerPresent);
    Require(messages.empty(), messages.empty() ? "no D3D11 warnings" : messages.front());
}

int main(int argc, char** argv) {
    return RunGpuSuite("HollowAntiAliasRenderTests", argc, argv);
}
