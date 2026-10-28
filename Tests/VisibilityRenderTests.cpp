#include "GpuTestSupport.h"
#include "Engine/Assets/MeshData.h"

#include <SDL3/SDL_main.h>

#include <array>
#include <span>

using namespace hollow;
using namespace hollow::test;

HOLLOW_TEST(Visibility_UsesActualOffsetMeshBoundsInsteadOfEntityOrigin) {
    auto& renderer = Gpu().Renderer();
    Quad quad;
    quad.left = -101; quad.right = -99; quad.top = 1; quad.bottom = -1;
    RenderItem visible;
    visible.mesh = MakeQuadMesh(renderer, quad);
    DirectX::XMStoreFloat4x4(&visible.world, DirectX::XMMatrixTranslation(100, 0, 0));
    Require(visible.mesh->Bounds().min.x == -101 && visible.mesh->Bounds().max.x == -99,
        "GPU upload retains the actual local mesh AABB");
    RenderItem outside = visible;
    DirectX::XMStoreFloat4x4(&outside.world, DirectX::XMMatrixTranslation(110, 0, 0));
    const std::array<RenderItem, 2> items{visible, outside};
    renderer.SetFrustumCullingEnabled(false);
    const auto baseline = Gpu().Capture(items);
    renderer.SetFrustumCullingEnabled(true);
    const auto culled = Gpu().Capture(items);
    Require(culled.rgba == baseline.rgba, "bounds culling preserves every rendered pixel");
    RequirePixel(culled, 400, 300, {255, 255, 255, 255}, 0,
        "a large offset mesh stays visible even with its entity origin outside the camera");
    Require(renderer.Stats().visibleItems == 1 && renderer.Stats().culledItems == 1,
        "only the actual outside object is culled");
    renderer.SetFrustumCullingEnabled(false);
}

HOLLOW_TEST(Visibility_OffscreenCasterRetainsItsVisibleShadowAndNoBindingWarnings) {
    auto& renderer = Gpu().Renderer();
    bool debugLayer = false;
    static_cast<void>(RendererTestAccess::TakeDebugMessages(renderer, debugLayer));
    const std::array<ColoredVertex, 4> vertices{{
        {{-8, 0, -2}, {1, 1, 1, 1}, {0, 0}, {0, 1, 0}},
        {{-8, 0, 14}, {1, 1, 1, 1}, {0, 1}, {0, 1, 0}},
        {{8, 0, 14}, {1, 1, 1, 1}, {1, 1}, {0, 1, 0}},
        {{8, 0, -2}, {1, 1, 1, 1}, {1, 0}, {0, 1, 0}},
    }};
    constexpr std::array<std::uint32_t, 6> indices{0, 1, 2, 0, 2, 3};
    RenderItem ground;
    ground.mesh = renderer.CreateMesh(renderer.CreateVertexBuffer(vertices), renderer.CreateIndexBuffer(indices));
    ground.material = renderer.CreateMaterial({.7f, .7f, .7f, 1});
    RenderItem caster;
    caster.mesh = renderer.CreateMesh(RequireValue(MakeBoxMeshData({-.6f, -.6f, -.6f}, {.6f, .6f, .6f})));
    DirectX::XMStoreFloat4x4(&caster.world, DirectX::XMMatrixTranslation(-8, 8, 4));
    const std::array<RenderItem, 2> items{ground, caster};
    FrameMatrices frame;
    DirectX::XMStoreFloat4x4(&frame.view, DirectX::XMMatrixLookAtLH(DirectX::XMVectorSet(0, 2, -6, 1),
        DirectX::XMVectorSet(0, 0, 4, 1), DirectX::XMVectorSet(0, 1, 0, 0)));
    DirectX::XMStoreFloat4x4(&frame.projection, DirectX::XMMatrixPerspectiveFovLH(DirectX::XM_PI / 3,
        4.0f / 3, .1f, 50));
    FrameLighting light;
    light.ambientIntensity = .2f;
    light.directionalLightCount = 1;
    light.directionalLights[0] = {{1, -1, 0}, {1, 1, 1}, 1};
    light.shadow = {true, 30, .01f};
    renderer.SetFrustumCullingEnabled(false);
    const auto baseline = Gpu().Capture(items, frame, light);
    renderer.SetFrustumCullingEnabled(true);
    const auto culled = Gpu().Capture(items, frame, light);
    Require(renderer.Stats().visibleItems == 1 && renderer.Stats().shadowItems == 2,
        "the camera rejects the caster while the independent light volume retains it");
    Require(culled.rgba == baseline.rgba, "camera culling does not remove the visible shadow of an offscreen caster");
    const auto noCaster = Gpu().Capture(std::span(&ground, 1), frame, light);
    std::size_t differences = 0;
    for (std::size_t i = 0; i < culled.rgba.size(); i += 4) {
        if (culled.rgba[i] + 5 < noCaster.rgba[i]) ++differences;
    }
    Require(differences > 100, "the retained offscreen caster casts a measurable shadow inside the camera view");
    renderer.SetFrustumCullingEnabled(false);
    const auto messages = RendererTestAccess::TakeDebugMessages(renderer, debugLayer);
    Require(messages.empty(), messages.empty() ? "no culling/shadow binding warnings" : messages.front());
}

int main(int argc, char** argv) { return RunGpuSuite("HollowVisibilityRenderTests", argc, argv); }
