#include "GpuTestSupport.h"
#include "LightingOracle.h"
#include "Engine/Renderer/LightingMath.h"

#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <span>

using namespace hollow;
using namespace hollow::test;
namespace orc = hollow::test::oracle;

namespace {

TextureHandle TwoTexels(D3D11Renderer& renderer, std::array<std::uint8_t, 4> left,
        std::array<std::uint8_t, 4> right) {
    ImageData image;
    image.width = 2; image.height = 1;
    image.pixels.insert(image.pixels.end(), left.begin(), left.end());
    image.pixels.insert(image.pixels.end(), right.begin(), right.end());
    return renderer.CreateTexture(image, {ColorSpace::Srgb, false});
}

CapturedFrame Draw(const RenderItem& item, const FrameLighting& lighting = {}, const FrameMatrices& frame = {}) {
    return Gpu().Capture(std::span(&item, 1), frame, lighting);
}

// Independent CPU description of the water breakup contribution.  Keep this in the
// oracle rather than sampling/copying a GPU value: the contract is a bounded, world-space
// modulation of the reflected sky component.
double WaterBreakup(const orc::Vec3& world) {
    return .90 + .10 * std::sin(world.x * 1.7 + world.z * 2.3);
}

orc::Vec3 ExpectedWater(const orc::Vec3& world, const orc::Vec3& albedo,
        const orc::Vec3& ambient, double strength) {
    const double x = world.x, y = world.y;
    const double cosine = .5 / std::sqrt(x * x + y * y + .25);
    const double fresnel = (.02 + .98 * std::pow(1 - cosine, 5)) * strength;
    return orc::EncodeSrgb(albedo * ambient * (1 - fresnel)
        + ambient * fresnel * WaterBreakup(world));
}

orc::Vec3 WorldAtIdentityPixel(UINT x, UINT y, double depth) {
    return {(static_cast<double>(x) + .5) / 400.0 - 1.0,
        1.0 - (static_cast<double>(y) + .5) / 300.0, depth};
}

FrameMatrices ShadowCamera() {
    FrameMatrices frame;
    DirectX::XMStoreFloat4x4(&frame.view, DirectX::XMMatrixLookAtLH(DirectX::XMVectorSet(0, 7, -7, 1),
        DirectX::XMVectorZero(), DirectX::XMVectorSet(0, 1, 0, 0)));
    DirectX::XMStoreFloat4x4(&frame.projection, DirectX::XMMatrixPerspectiveFovLH(DirectX::XM_PI / 3,
        4.0f / 3, .1f, 50));
    return frame;
}

FrameLighting ShadowLight() {
    FrameLighting light;
    light.directionalLightCount = 1;
    light.directionalLights[0].direction = {0, -1, 0};
    light.shadow = {true, 12, .01f};
    return light;
}

} // namespace

HOLLOW_TEST(Surface_CutoutUsesTextureVertexAndMaterialAlphaAndDefaultStaysOpaque) {
    auto& renderer = Gpu().Renderer();
    Quad quad;
    quad.color[3] = .8f;
    const auto texture = TwoTexels(renderer, {100, 150, 60, 80}, {100, 150, 60, 255});
    SurfaceSettings surface;
    surface.alphaCutoff = .5f;
    RenderItem item;
    item.mesh = MakeQuadMesh(renderer, quad);
    item.material = renderer.CreateMaterial({1, 1, 1, .8f}, texture,
        {TextureFilter::Point, TextureAddress::Clamp}, {}, {}, 1, surface);
    const auto cut = Draw(item);
    RequirePixel(cut, 300, 300, kClearPixel, 0, "alpha product below threshold leaves background/depth untouched");
    RequirePixel(cut, 500, 300, {100, 150, 60, 163}, 1, "visible texel retains original alpha product");
    item.material = renderer.CreateMaterial({1, 1, 1, .8f}, texture,
        {TextureFilter::Point, TextureAddress::Clamp});
    RequirePixel(Draw(item), 300, 300, {100, 150, 60, 51}, 1,
        "default cutoff zero preserves the original opaque rendering of low-alpha pixels");
}

HOLLOW_TEST(Surface_TwoSidedMaterialDrawsBackFacesWithoutChangingDefaultCulling) {
    auto& renderer = Gpu().Renderer();
    const auto vertices = QuadVertices(Quad{});
    constexpr std::array<std::uint32_t, 6> backIndices{0, 2, 1, 0, 3, 2};
    RenderItem item;
    item.mesh = renderer.CreateMesh(renderer.CreateVertexBuffer(vertices), renderer.CreateIndexBuffer(backIndices));
    item.material = renderer.CreateMaterial({.4f, .6f, .2f, 1});
    RequirePixel(Draw(item), 400, 300, kClearPixel, 0, "ordinary back faces remain culled");
    SurfaceSettings surface;
    surface.twoSided = true;
    item.material = renderer.CreateMaterial({.4f, .6f, .2f, 1}, {}, {}, {}, {}, 1, surface);
    RequirePixel(Draw(item), 400, 300, {102, 153, 51, 255}, 1, "two-sided foliage surface remains visible from behind");
}

HOLLOW_TEST(Surface_CutoutDiscardsTheSameCoverageInShadowDepth) {
    auto& renderer = Gpu().Renderer();
    auto quad = Quad{};
    quad.left = -1.5f; quad.right = 1.5f; quad.top = 1.5f; quad.bottom = -1.5f;
    const auto texture = TwoTexels(renderer, {255, 255, 255, 0}, {255, 255, 255, 255});
    RenderItem item;
    item.mesh = MakeQuadMesh(renderer, quad);
    DirectX::XMStoreFloat4x4(&item.world, DirectX::XMMatrixRotationX(DirectX::XM_PIDIV2)
        * DirectX::XMMatrixTranslation(0, 2.5f, 0));
    item.material = renderer.CreateMaterial({1, 1, 1, 1}, texture, {TextureFilter::Point, TextureAddress::Clamp});
    auto light = ShadowLight();
    light.shadow.resolution = 512;
    static_cast<void>(Draw(item, light, ShadowCamera()));
    const auto opaque = RendererTestAccess::CaptureShadowMap(renderer);
    SurfaceSettings surface;
    surface.alphaCutoff = .5f;
    item.material = renderer.CreateMaterial({1, 1, 1, 1}, texture,
        {TextureFilter::Point, TextureAddress::Clamp}, {}, {}, 1, surface);
    static_cast<void>(Draw(item, light, ShadowCamera()));
    const auto cut = RendererTestAccess::CaptureShadowMap(renderer);
    const auto covered = [](const CapturedShadowMap& map) {
        return std::count_if(map.depth.begin(), map.depth.end(), [](float value) { return value < .99999f; });
    };
    const auto opaqueCount = covered(opaque), cutCount = covered(cut);
    Require(opaqueCount > 100, "the production shadow map contains the complete caster");
    Require(cutCount > opaqueCount / 3 && cutCount < opaqueCount * 2 / 3,
        "the alpha mask removes half of the actual shadow depth coverage");
    static_cast<void>(Draw(item, ShadowLight(), ShadowCamera())); // restore default quality
}

HOLLOW_TEST(Surface_HemisphereAmbientMatchesIndependentLinearColorReference) {
    auto& renderer = Gpu().Renderer();
    FrameLighting light;
    light.hemisphere = {true, {.62f, .74f, .91f}, {.30f, .23f, .16f}, .7f};
    const auto material = renderer.CreateMaterial({.7f, .6f, .5f, 1});
    for (float ny : {-1.0f, 0.0f, 1.0f}) {
        auto quad = Quad{};
        quad.normal = ny == 0 ? std::array<float, 3>{0, 0, -1} : std::array<float, 3>{0, ny, 0};
        RenderItem item;
        item.mesh = MakeQuadMesh(renderer, quad); item.material = material;
        const double blend = (ny + 1) * .5;
        const auto sky = orc::DecodeSrgb(orc::Vec3{.62f, .74f, .91f});
        const auto ground = orc::DecodeSrgb(orc::Vec3{.30f, .23f, .16f});
        const auto expected = orc::To8Bit(orc::EncodeSrgb(orc::DecodeSrgb(orc::Vec3{.7f, .6f, .5f})
            * (ground * (1 - blend) + sky * blend) * .7));
        RequirePixel(Draw(item, light), 400, 300, {expected[0], expected[1], expected[2], 255}, 1,
            "hemisphere interpolation happens in linear light and follows normal orientation");
    }
}

HOLLOW_TEST(Surface_UvMotionUsesExplicitFrameTimeAndWaterReflectionMatchesFresnel) {
    auto& renderer = Gpu().Renderer();
    RenderItem item;
    item.mesh = MakeQuadMesh(renderer, Quad{});
    const auto texture = TwoTexels(renderer, {220, 40, 30, 255}, {30, 50, 220, 255});
    SurfaceSettings moving;
    moving.uvVelocity = {.5f, 0};
    item.material = renderer.CreateMaterial({1, 1, 1, 1}, texture,
        {TextureFilter::Point, TextureAddress::Wrap}, {}, {}, 1, moving);
    FrameLighting light;
    RequirePixel(Draw(item, light), 300, 300, {220, 40, 30, 255}, 1, "time zero keeps authored texture coordinates");
    light.timeSeconds = 1;
    RequirePixel(Draw(item, light), 300, 300, {30, 50, 220, 255}, 1, "explicit frame time scrolls material sampling");
    moving = {};
    moving.waterReflection = .8f;
    item.material = renderer.CreateMaterial({.2f, .3f, .4f, 1}, {}, {}, {}, {}, 1, moving);
    light.ambientColor = {.6f, .7f, .9f}; light.ambientIntensity = .8f;
    const auto frame = Draw(item, light);
    for (const auto point : {std::array<UINT, 2>{400, 300}, std::array<UINT, 2>{240, 180}}) {
        const auto world = WorldAtIdentityPixel(point[0], point[1], .5);
        const auto ambient = orc::DecodeSrgb(orc::Vec3{.6f, .7f, .9f}) * .8;
        Require(WaterBreakup(world) >= .8 && WaterBreakup(world) <= 1.0,
            "water breakup oracle remains bounded around the reflected sky response");
        const auto expected = orc::To8Bit(ExpectedWater(world,
            orc::DecodeSrgb(orc::Vec3{.2f, .3f, .4f}), ambient, .8));
        RequirePixel(frame, point[0], point[1], {expected[0], expected[1], expected[2], 255}, 2,
            "water's sky response follows dielectric Fresnel and world-space breakup in linear light");
    }

    // Explicit water mode uses its own strength, while mode 1 with zero strength
    // remains compatible with the legacy waterReflection contract.
    moving.responseMode = 1;
    moving.responseStrength = .4f;
    item.material = renderer.CreateMaterial({.2f, .3f, .4f, 1}, {}, {}, {}, {}, 1, moving);
    const auto explicitResponse = Draw(item, light);
    const auto world = WorldAtIdentityPixel(400, 300, .5);
    const auto ambient = orc::DecodeSrgb(orc::Vec3{.6f, .7f, .9f}) * .8;
    const auto explicitExpected = orc::To8Bit(ExpectedWater(world,
        orc::DecodeSrgb(orc::Vec3{.2f, .3f, .4f}), ambient, .4));
    RequirePixel(explicitResponse, 400, 300,
        {explicitExpected[0], explicitExpected[1], explicitExpected[2], 255}, 2,
        "explicit mode uses responseStrength as the final water response factor");
    Require(frame.rgba[(300 * frame.width + 400) * 4] != explicitResponse.rgba[(300 * explicitResponse.width + 400) * 4],
        "legacy and explicit water strengths have distinct numeric oracles");
}

HOLLOW_TEST(Surface_ResponseSettingsRejectInvalidModeAndStrength) {
    auto& renderer = Gpu().Renderer();
    for (const int mode : {-1, 5}) {
        SurfaceSettings surface; surface.responseMode = mode;
        bool rejected = false;
        try { static_cast<void>(renderer.CreateMaterial({1, 1, 1, 1}, {}, {}, {}, {}, 1, surface)); }
        catch (const std::invalid_argument&) { rejected = true; }
        Require(rejected, "unsupported response mode is rejected");
    }
    SurfaceSettings surface; surface.responseStrength = std::numeric_limits<float>::quiet_NaN();
    bool rejected = false;
    try { static_cast<void>(renderer.CreateMaterial({1, 1, 1, 1}, {}, {}, {}, {}, 1, surface)); }
    catch (const std::invalid_argument&) { rejected = true; }
    Require(rejected, "non-finite response strength is rejected");
    for (const float amount : {std::numeric_limits<float>::quiet_NaN(), -0.01f, 1.01f}) {
        surface = {};
        surface.waterBreakupAmount = amount;
        RequireThrows<std::invalid_argument>([&] { static_cast<void>(renderer.CreateMaterial({1, 1, 1, 1}, {}, {}, {}, {}, 1, surface)); },
            "water breakup amount rejects non-finite and out-of-range values");
    }
    surface = {};
    surface.waterBreakupAmount = .04f;
    static_cast<void>(renderer.CreateMaterial({1, 1, 1, 1}, {}, {}, {}, {}, 1, surface));
}

HOLLOW_TEST(Surface_BlendedGlazingIsDrawnAfterOpaqueItemsFarToNearAndCastsNoShadow) {
    auto& renderer = Gpu().Renderer();
    bool debugLayer = false;
    static_cast<void>(RendererTestAccess::TakeDebugMessages(renderer, debugLayer));
    const auto quadAt = [&](float depth) { Quad quad; quad.depth = depth; return MakeQuadMesh(renderer, quad); };
    SurfaceSettings glazing;
    glazing.alphaBlend = true;
    RenderItem red, blue, green;
    red.mesh = quadAt(.7f);
    red.material = renderer.CreateMaterial({1, 0, 0, 1});
    blue.mesh = quadAt(.4f);
    blue.material = renderer.CreateMaterial({0, 0, 1, .5f}, {}, {}, {}, {}, 1, glazing);
    green.mesh = quadAt(.3f);
    green.material = renderer.CreateMaterial({0, 1, 0, .5f}, {}, {}, {}, {}, 1, glazing);
    // Submitted nearest first and the opaque wall last: the renderer must still draw the wall,
    // then blue over it, then green over both (a blend of blend results in the 8-bit target).
    const std::array<RenderItem, 3> items{green, blue, red};
    const auto frame = Gpu().Capture(items);
    RequirePixel(frame, 400, 300, {64, 128, 64, 255}, 2,
        "blended panes are composited far to near over the opaque item behind them");
    Require(renderer.Stats().blendedItems == 2, "two visible blended items are counted");
    const std::array<RenderItem, 1> opaqueOnly{red};
    RequirePixel(Gpu().Capture(opaqueOnly), 400, 300, {255, 0, 0, 255}, 0, "the opaque wall alone is unchanged");
    Require(renderer.Stats().blendedItems == 0, "frames without blended items report none");

    // A pane in front of nothing shows the clear color through it, and never occludes what is drawn
    // later behind it: blended surfaces do not write depth.
    const std::array<RenderItem, 1> glassOnly{blue};
    RequirePixel(Gpu().Capture(glassOnly), 400, 300, {23, 36, 176, 255}, 2, "the pane blends with the background");

    // The shadow pass only sees the opaque caster.
    auto light = ShadowLight();
    light.shadow.resolution = 512;
    std::array<RenderItem, 2> lit{blue, red};
    for (auto& item : lit) {
        DirectX::XMStoreFloat4x4(&item.world, DirectX::XMMatrixRotationX(DirectX::XM_PIDIV2)
            * DirectX::XMMatrixTranslation(0, 2.5f, 0));
    }
    static_cast<void>(Gpu().Capture(lit, ShadowCamera(), light));
    Require(renderer.Stats().shadowItems == 1, "blended glazing is left out of the shadow map");
    renderer.SetFrustumCullingEnabled(true);
    static_cast<void>(Gpu().Capture(lit, ShadowCamera(), light));
    Require(renderer.Stats().shadowItems == 1,"light-frustum culling must not reintroduce filtered glass casters");
    const std::array<RenderItem,1> onlyLitGlass{lit[0]};
    static_cast<void>(Gpu().Capture(onlyLitGlass,ShadowCamera(),light));
    Require(renderer.Stats().shadowItems == 0 && renderer.Stats().shadowDrawCalls == 0,
        "with culling enabled, glass alone submits no shadow geometry");
    renderer.SetFrustumCullingEnabled(false);
    const auto messages = RendererTestAccess::TakeDebugMessages(renderer, debugLayer);
    Require(messages.empty(), messages.empty() ? "no debug warnings" : messages.front());
}

HOLLOW_TEST(Surface_GlazingReflectsTheEnvironmentAtGrazingAnglesAndTransmitsHeadOn) {
    auto& renderer = Gpu().Renderer();
    SurfaceSettings glass;
    glass.alphaBlend = true;
    glass.twoSided = true;
    glass.responseMode = 3;
    glass.responseStrength = .85f;
    RenderItem wall, pane;
    Quad back; back.depth = .8f; back.left = back.bottom = -2; back.right = back.top = 2;
    wall.mesh = MakeQuadMesh(renderer, back);
    wall.material = renderer.CreateMaterial({1, 0, 0, 1});
    Quad front; front.depth = .45f;
    pane.mesh = MakeQuadMesh(renderer, front);
    pane.material = renderer.CreateMaterial({.6f, .67f, .66f, .14f}, {}, {}, {}, {}, 1, glass);
    const std::array<RenderItem, 2> items{pane, wall};
    const auto frame = Gpu().Capture(items);
    const auto at = [&](const CapturedFrame& f, UINT x, UINT y) { return &f.rgba[(y * f.width + x) * 4]; };
    const auto* headOn = at(frame, 400, 300);
    Require(headOn[0] > 200 && headOn[1] < 90 && headOn[2] < 90,
        "seen head-on, a lightly tinted pane mostly shows the red room behind it");
    Require(headOn[1] > 10, "the pane still adds its tint and a little reflected light");
    // The same pane turned almost edge-on reflects far more than it transmits.
    Quad centered; centered.depth = 0;
    RenderItem grazing = pane;
    grazing.mesh = MakeQuadMesh(renderer, centered);
    DirectX::XMStoreFloat4x4(&grazing.world, DirectX::XMMatrixRotationY(1.45f)
        * DirectX::XMMatrixTranslation(0, 0, .45f));
    const std::array<RenderItem, 2> edgeOn{grazing, wall};
    const auto frameEdge = Gpu().Capture(edgeOn);
    std::size_t reflective = 0;
    for (UINT x = 300; x < 500; ++x) {
        const auto* p = at(frameEdge, x, 300);
        if (p[1] > 80 && p[2] > 80) ++reflective;
    }
    Require(reflective > 10, "at grazing angles the environment reflection dominates the pane");
    const auto opaque = renderer.CreateMaterial({.6f, .67f, .66f, .14f}, {}, {}, {}, {}, 1,
        [] { SurfaceSettings s; s.responseMode = 3; s.responseStrength = .85f; return s; }());
    RenderItem solid = pane;
    solid.material = opaque;
    const std::array<RenderItem, 2> solidItems{solid, wall};
    const auto solidFrame = Gpu().Capture(solidItems);
    const auto* opaquePane = at(solidFrame, 400, 300);
    Require(opaquePane[0] < 200, "without alphaBlend the same response is an opaque reflective surface");
}

HOLLOW_TEST(Surface_AuthoredFoliageKeepsCrownNormalsOnBackFacesAndTransmitsBacklight) {
    auto& renderer = Gpu().Renderer();
    const auto vertices = QuadVertices(Quad{});
    constexpr std::array<std::uint32_t, 6> backIndices{0, 2, 1, 0, 3, 2};
    RenderItem leaf;
    leaf.mesh = renderer.CreateMesh(renderer.CreateVertexBuffer(vertices), renderer.CreateIndexBuffer(backIndices));
    const auto material = [&](int mode, float strength = .6f) {
        SurfaceSettings surface;
        surface.twoSided = true;
        surface.alphaCutoff = .3f;
        surface.responseMode = mode;
        surface.responseStrength = strength;
        return renderer.CreateMaterial({.3f, .5f, .2f, 1}, {}, {}, {}, {}, 1, surface);
    };
    FrameLighting light;
    light.ambientIntensity = .2f;
    light.directionalLightCount = 1;
    light.directionalLights[0].direction = {0, 0, 1}; // from the camera side toward +Z
    const auto luminance = [](const CapturedFrame& f) {
        const auto* p = &f.rgba[(300 * f.width + 400) * 4];
        return .299 * p[0] + .587 * p[1] + .114 * p[2];
    };
    // The vertex normal faces the camera and the light; the triangle is a back face. Legacy
    // two-sided foliage flips the normal away from the light, authored foliage keeps it.
    leaf.material = material(2);
    const double flipped = luminance(Draw(leaf, light));
    leaf.material = material(4);
    const double kept = luminance(Draw(leaf, light));
    Require(kept > flipped + 40, "authored foliage keeps its crown normal on back faces");
    // Light from behind the leaf toward the camera: the crown side facing the viewer receives no
    // direct light, so only the translucency (scaled by the response strength) can brighten it.
    light.directionalLights[0].direction = {0, 0, -1};
    leaf.material = material(4, 0.0f);
    const double opaqueBack = luminance(Draw(leaf, light));
    leaf.material = material(4);
    const double backlit = luminance(Draw(leaf, light));
    Require(backlit > opaqueBack + 20, "authored foliage transmits light from behind the crown");
}

HOLLOW_TEST(Surface_QualityAndNewSettingsValidateAndResizeWithoutWarnings) {
    auto& renderer = Gpu().Renderer();
    bool debugLayer = false;
    static_cast<void>(RendererTestAccess::TakeDebugMessages(renderer, debugLayer));
    auto light = ShadowLight();
    RenderItem item;
    item.mesh = MakeQuadMesh(renderer, Quad{});
    for (const unsigned resolution : {512u, 1024u, 2048u}) {
        light.shadow.resolution = resolution;
        static_cast<void>(Draw(item, light, ShadowCamera()));
        const auto map = RendererTestAccess::CaptureShadowMap(renderer);
        Require(map.width == resolution && map.height == resolution, "quality selects the real GPU shadow dimensions");
        const auto constants = RendererTestAccess::PrepareFrameConstants(ShadowCamera(), light);
        RequireNear(constants.shadowParams.w, 1.0 / resolution, 1e-8, "shadow filtering uses the selected texel size");
    }
    light.shadow.resolution = 123;
    Require(!ValidateLighting(light), "unsupported shadow resolution is rejected");
    light = {};
    light.timeSeconds = std::numeric_limits<float>::quiet_NaN();
    Require(!ValidateLighting(light), "animation time must be finite");
    SurfaceSettings invalid;
    invalid.alphaCutoff = -1;
    RequireThrows<std::invalid_argument>([&] { static_cast<void>(renderer.CreateMaterial({}, {}, {}, {}, {}, 1, invalid)); },
        "invalid cutout threshold is rejected before rendering");
    const auto messages = RendererTestAccess::TakeDebugMessages(renderer, debugLayer);
    Require(messages.empty(), messages.empty() ? "no debug warnings" : messages.front());
}

HOLLOW_TEST(Surface_GpuTimestampsAreAsynchronousAndDrawCountersDescribeRealInstancing) {
    auto& renderer = Gpu().Renderer();
    bool debugLayer = false;
    static_cast<void>(RendererTestAccess::TakeDebugMessages(renderer, debugLayer));
    renderer.SetGpuTimingEnabled(true);
    RenderItem item;
    item.mesh = MakeQuadMesh(renderer, Quad{});
    const std::array<RenderItem, 2> items{item, item};
    for (int frame = 0; frame < 10; ++frame) static_cast<void>(Gpu().Capture(items));
    const auto stats = renderer.Stats();
    Require(stats.submittedItems == 2 && stats.visibleItems == 2 && stats.colorDrawCalls == 1
        && stats.colorTriangles == 4, "two indexed instances really produce one color draw of four triangles");
    Require(stats.gpu.valid && stats.gpu.frameId > 0 && std::isfinite(stats.gpu.totalMs)
        && stats.gpu.totalMs >= 0, "GPU timestamps publish a completed, non-disjoint frame without waiting");
    RequireNear(stats.gpu.totalMs, stats.gpu.shadowMs + stats.gpu.sceneMs + stats.gpu.postMs,
        1e-6, "GPU pass timings sum to the captured total");
    renderer.SetGpuTimingEnabled(false);
    static_cast<void>(Gpu().Capture(items));
    Require(!renderer.Stats().gpu.valid, "disabled timing reports unavailable instead of a synthetic zero duration");
    const auto messages = RendererTestAccess::TakeDebugMessages(renderer, debugLayer);
    Require(messages.empty(), messages.empty() ? "no query/binding warnings" : messages.front());
}

int main(int argc, char** argv) { return RunGpuSuite("HollowSurfaceRenderTests", argc, argv); }
