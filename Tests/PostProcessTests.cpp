#include "GpuTestSupport.h"

#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

using namespace hollow;
using namespace hollow::test;

namespace {

// Unequal rectangles, different colors and different alpha at all four corners expose flips, crops,
// scaling and incorrect edge coverage. Identity view/projection gives exact pixel-aligned boundaries.
std::vector<RenderItem> AsymmetricScene(D3D11Renderer& renderer) {
    std::array<Quad, 4> quads{};
    quads[0].left = -1.0f; quads[0].top = 1.0f; quads[0].right = -0.25f; quads[0].bottom = 0.25f;
    quads[0].color = {0.8f, 0.1f, 0.2f, 0.3f};
    quads[1].left = -0.25f; quads[1].top = 1.0f; quads[1].right = 1.0f; quads[1].bottom = 0.25f;
    quads[1].color = {0.1f, 0.6f, 0.3f, 0.5f};
    quads[2].left = -1.0f; quads[2].top = 0.25f; quads[2].right = -0.25f; quads[2].bottom = -1.0f;
    quads[2].color = {0.2f, 0.3f, 0.7f, 0.7f};
    quads[3].left = -0.25f; quads[3].top = 0.25f; quads[3].right = 1.0f; quads[3].bottom = -1.0f;
    quads[3].color = {0.4f, 0.5f, 0.1f, 0.9f};
    std::vector<RenderItem> items;
    for (const Quad& quad : quads) {
        RenderItem item;
        item.mesh = MakeQuadMesh(renderer, quad);
        items.push_back(std::move(item));
    }
    return items;
}

void RequireSameFrame(const CapturedFrame& actual, const CapturedFrame& expected,
        std::string_view label) {
    Require(actual.width == expected.width && actual.height == expected.height, "frame dimensions match");
    for (UINT y = 0; y < actual.height; ++y) {
        for (UINT x = 0; x < actual.width; ++x) {
            RequirePixel(actual, x, y, PixelAt(expected, x, y), 1, label);
        }
    }
}

Rgba AdjustedPixel(Rgba source, float exposure, float contrast) {
    for (std::size_t channel = 0; channel < 3; ++channel) {
        const double exposed = static_cast<double>(source[channel]) / 255.0 * std::exp2(exposure);
        const double adjusted = (exposed - 0.5) * contrast + 0.5;
        source[channel] = static_cast<int>(std::lround(std::clamp(adjusted, 0.0, 1.0) * 255.0));
    }
    return source;
}

} // namespace

HOLLOW_TEST(PostProcessSettingsValidateFiniteRange) {
    RequireOk(ValidatePostProcessSettings({true, 0, 1}));
    RequireOk(ValidatePostProcessSettings({true, -8, 0}));
    RequireOk(ValidatePostProcessSettings({true, 8, 4}));
    for (const float exposure : {std::numeric_limits<float>::quiet_NaN(),
            std::numeric_limits<float>::infinity(), -8.1f, 8.1f}) {
        RequireError(ValidatePostProcessSettings({true, exposure, 1}), ErrorCode::InvalidArgument, "exposure");
    }
    for (const float contrast : {std::numeric_limits<float>::quiet_NaN(),
            std::numeric_limits<float>::infinity(), -0.1f, 4.1f}) {
        RequireError(ValidatePostProcessSettings({true, 0, contrast}), ErrorCode::InvalidArgument, "contrast");
    }
}

HOLLOW_TEST(PostProcessIdentityPreservesEveryPixelAndOrientation) {
    auto& renderer = Gpu().Renderer();
    const auto items = AsymmetricScene(renderer);
    RequireOk(renderer.SetPostProcess({false, 0, 1}));
    const auto direct = Gpu().Capture(items);
    RequirePixel(direct, 0, 0, {204, 26, 51, 77}, 1, "top-left authored color");
    RequirePixel(direct, direct.width - 1, 0, {26, 153, 77, 128}, 1, "top-right authored color");
    RequirePixel(direct, 0, direct.height - 1, {51, 77, 179, 179}, 1, "bottom-left authored color");
    RequirePixel(direct, direct.width - 1, direct.height - 1, {102, 128, 26, 230}, 1,
        "bottom-right authored color");

    RequireOk(renderer.SetPostProcess({true, 0, 1}));
    const auto processed = Gpu().Capture(items);
    RequireSameFrame(processed, direct, "identity post-process preserves the complete scene");
    RequireOk(renderer.SetPostProcess({false, 0, 1}));
}

HOLLOW_TEST(PostProcessExposureContrastAndAlphaMatchPixelReference) {
    auto& renderer = Gpu().Renderer();
    const auto items = AsymmetricScene(renderer);
    RequireOk(renderer.SetPostProcess({false, 0, 1}));
    const auto direct = Gpu().Capture(items);
    // Non-identity settings also prove the optional post-process resources really ran: a silent
    // fallback to direct rendering cannot pass these comparisons.
    for (const PostProcessSettings settings : {PostProcessSettings{true, 1, 1},
            PostProcessSettings{true, -1, 1.4f}, PostProcessSettings{true, 0, 0}}) {
        RequireOk(renderer.SetPostProcess(settings));
        const auto processed = Gpu().Capture(items);
        for (UINT y = 0; y < processed.height; ++y) {
            for (UINT x = 0; x < processed.width; ++x) {
                RequirePixel(processed, x, y, AdjustedPixel(PixelAt(direct, x, y),
                    settings.exposure, settings.contrast), 1, "exposure/contrast with unchanged alpha");
            }
        }
    }
    RequireOk(renderer.SetPostProcess({false, 0, 1}));
}

HOLLOW_TEST(PostProcessCanToggleOffWithoutChangingDirectRendering) {
    auto& renderer = Gpu().Renderer();
    const auto items = AsymmetricScene(renderer);
    RequireOk(renderer.SetPostProcess({false, 0, 1}));
    const auto direct = Gpu().Capture(items);
    RequireOk(renderer.SetPostProcess({true, 1, 2}));
    static_cast<void>(Gpu().Capture(items));
    RequireOk(renderer.SetPostProcess({false, 1, 2}));
    RequireSameFrame(Gpu().Capture(items), direct, "disabling post-process restores the direct path");
    RequireOk(renderer.SetPostProcess({false, 0, 1}));
}

HOLLOW_TEST(PostProcessIdentitySurvivesResizeAndLeavesNoDebugWarnings) {
    auto& renderer = Gpu().Renderer();
    const auto items = AsymmetricScene(renderer);
    bool layerPresent = false;
    static_cast<void>(RendererTestAccess::TakeDebugMessages(renderer, layerPresent));
    RendererTestAccess::Resize(renderer, 317, 239);
    RequireOk(renderer.SetPostProcess({false, 0, 1}));
    const auto direct = RendererTestAccess::Capture(renderer, kClearColor, items);
    Require(direct.width == 317 && direct.height == 239, "resized render target has the requested dimensions");
    RequireOk(renderer.SetPostProcess({true, 0, 1}));
    const auto processed = RendererTestAccess::Capture(renderer, kClearColor, items);
    RequireSameFrame(processed, direct, "identity post-process uses resized scene resources");
    RequireOk(renderer.SetPostProcess({false, 0, 1}));
    RendererTestAccess::Resize(renderer, kTargetWidth, kTargetHeight);
    const auto messages = RendererTestAccess::TakeDebugMessages(renderer, layerPresent);
    Require(messages.empty(), messages.empty() ? "no D3D11 warnings" : messages.front());
}

int main(int argc, char** argv) {
    return RunGpuSuite("HollowPostProcessTests", argc, argv);
}
