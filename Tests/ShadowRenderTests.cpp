// GPU tests of the directional shadow mapping, through the production draw path (the same validation, shadow
// pass and color pass as RenderFrame, see RendererTestAccess::Capture). A sun shines on a ground plane with a
// cube floating above it; the pixels the Direct3D 11 pipeline really rendered are compared with
//   * the independent CPU lighting reference (LightingOracle.h): a point in the shadow receives only the
//     ambient light (plus the unshadowed fill light), a point outside the shadow the full sun,
//   * the same frame rendered with shadows disabled (nothing outside the shadow may change: no acne),
// and the shadow map itself is read back to show that the casters really were drawn into it, by the
// instanced path and by the single-draw fallbacks alike, with identical results.

#include "Game/CubeGeometry.h"
#include "Game/SceneGeometry.h"

#include "Engine/Renderer/LightingMath.h"

#include "GpuTestSupport.h"
#include "LightingOracle.h"

#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <vector>

using namespace hollow;
using namespace hollow::test;
using namespace DirectX;
namespace orc = hollow::test::oracle;

namespace {

constexpr float kLightX = 0.3f;
constexpr float kLightY = -1.0f;
constexpr float kLightZ = 0.2f;

// The camera looks down on the scene from behind and above.
FrameMatrices SceneFrame(UINT width = kTargetWidth, UINT height = kTargetHeight) {
    FrameMatrices frame;
    XMStoreFloat4x4(&frame.view, XMMatrixLookAtLH(XMVectorSet(-1.0f, 10.0f, -9.0f, 1.0f),
        XMVectorSet(0.5f, 0.0f, 0.5f, 1.0f), XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f)));
    XMStoreFloat4x4(&frame.projection, XMMatrixPerspectiveFovLH(XM_PI / 3.0f,
        static_cast<float>(width) / static_cast<float>(height), 0.1f, 100.0f));
    return frame;
}

orc::Scene SceneOracle(bool sun, bool fill, orc::Vec3 sunDirection = {kLightX, kLightY, kLightZ}) {
    orc::Scene scene;
    scene.ambientColor = {0.62, 0.70, 0.85};
    scene.ambientIntensity = 0.30;
    scene.camera = {-1.0, 10.0, -9.0};
    if (sun) {
        scene.lights.push_back({sunDirection, {1.0, 0.95, 0.85}, 1.0});
    }
    if (fill) {
        scene.lights.push_back({{-0.6, -0.3, -0.7}, {0.55, 0.65, 0.85}, 0.3});
    }
    return scene;
}

FrameLighting Lighting(bool shadows, bool fill = false) {
    FrameLighting lighting;
    lighting.ambientColor = {0.62f, 0.70f, 0.85f};
    lighting.ambientIntensity = 0.30f;
    lighting.directionalLights[0] = DirectionalLight{{kLightX, kLightY, kLightZ}, {1.00f, 0.95f, 0.85f}, 1.00f};
    lighting.directionalLightCount = 1;
    if (fill) {
        lighting.directionalLights[1] = DirectionalLight{{-0.60f, -0.30f, -0.70f}, {0.55f, 0.65f, 0.85f}, 0.30f};
        lighting.directionalLightCount = 2;
    }
    lighting.shadow.enabled = shadows;
    lighting.shadow.maxDistance = 40.0f;
    return lighting;
}

RenderItem Item(const MeshHandle& mesh, const MaterialHandle& material, const XMMATRIX& world = XMMatrixIdentity()) {
    RenderItem item;
    item.mesh = mesh;
    item.material = material;
    XMStoreFloat4x4(&item.world, world);
    return item;
}

struct Fixture {
    D3D11Renderer& renderer = Gpu().Renderer();
    MeshHandle ground = renderer.CreateMesh(renderer.CreateVertexBuffer(game::GroundVertices),
        renderer.CreateIndexBuffer(game::GroundIndices));
    MeshHandle cube = renderer.CreateMesh(renderer.CreateVertexBuffer(game::CubeVertices),
        renderer.CreateIndexBuffer(game::CubeIndices));
    XMFLOAT4 groundBase{0.85f, 0.95f, 0.85f, 1.0f};
    MaterialHandle groundMaterial = renderer.CreateMaterial(groundBase);
    MaterialHandle cubeMaterial = renderer.CreateMaterial({1, 1, 1, 1});
    MaterialHandle otherCubeMaterial = renderer.CreateMaterial({1, 1, 1, 1}); // same look, another object: no batching

    // The ground plus a cube floating at (0, 2, 0).
    std::vector<RenderItem> OneCube() const {
        return {Item(ground, groundMaterial), Item(cube, cubeMaterial, XMMatrixTranslation(0.0f, 2.0f, 0.0f))};
    }

    orc::Surface GroundSurface() const {
        orc::Surface surface;
        surface.albedo = orc::Albedo({1, 1, 1}, {groundBase.x, groundBase.y, groundBase.z});
        return surface;
    }
};

struct Screen {
    double x;
    double y;
};

Screen ToScreen(const FrameMatrices& frame, const orc::Vec3& world, UINT width = kTargetWidth, UINT height = kTargetHeight) {
    const XMVECTOR clip = XMVector3TransformCoord(XMVectorSet(static_cast<float>(world.x), static_cast<float>(world.y),
        static_cast<float>(world.z), 1.0f), XMLoadFloat4x4(&frame.view) * XMLoadFloat4x4(&frame.projection));
    return {(XMVectorGetX(clip) + 1.0f) * 0.5f * static_cast<float>(width),
        (1.0f - XMVectorGetY(clip)) * 0.5f * static_cast<float>(height)};
}

// True when the line of sight from the camera of SceneFrame to a ground point passes through the floating cube
// (its box is [-0.75, 0.75] x [1.25, 2.75] x [-0.75, 0.75]): the pixel then shows the cube, not the ground.
bool HiddenBehindTheCube(const orc::Vec3& point) {
    const orc::Vec3 eye{-1.0, 10.0, -9.0};
    const orc::Vec3 direction = point - eye;
    const double low[3] = {-0.75, 1.25, -0.75};
    const double high[3] = {0.75, 2.75, 0.75};
    const double origin[3] = {eye.x, eye.y, eye.z};
    const double step[3] = {direction.x, direction.y, direction.z};
    double enter = 0.0;
    double leave = 1.0;
    for (int axis = 0; axis < 3; ++axis) {
        if (std::abs(step[axis]) < 1e-12) {
            if (origin[axis] < low[axis] || origin[axis] > high[axis]) {
                return false;
            }
            continue;
        }
        const double t1 = (low[axis] - origin[axis]) / step[axis];
        const double t2 = (high[axis] - origin[axis]) / step[axis];
        enter = std::max(enter, std::min(t1, t2));
        leave = std::min(leave, std::max(t1, t2));
    }
    return enter < leave;
}

Rgba GroundPixel(const CapturedFrame& captured, const FrameMatrices& frame, const orc::Vec3& point) {
    const Screen screen = ToScreen(frame, point, captured.width, captured.height);
    Require(screen.x >= 0 && screen.y >= 0 && screen.x < captured.width && screen.y < captured.height, "probe inside the view");
    return PixelAt(captured, static_cast<UINT>(screen.x), static_cast<UINT>(screen.y));
}

Rgba Expected(const orc::Vec3& color) {
    const auto bytes = orc::To8Bit(color);
    return {bytes[0], bytes[1], bytes[2], 255};
}

int Luma(const Rgba& pixel) { return pixel[0] + pixel[1] + pixel[2]; }

CapturedFrame Capture(const std::vector<RenderItem>& items, const FrameMatrices& frame, const FrameLighting& lighting) {
    return Gpu().Capture(items, frame, lighting);
}

std::size_t DifferingPixels(const CapturedFrame& a, const CapturedFrame& b, int tolerance) {
    Require(a.width == b.width && a.height == b.height, "same size");
    std::size_t count = 0;
    for (UINT y = 0; y < a.height; ++y) {
        for (UINT x = 0; x < a.width; ++x) {
            if (!Matches(PixelAt(a, x, y), PixelAt(b, x, y), tolerance)) {
                ++count;
            }
        }
    }
    return count;
}

// Depth of the shadow map at the texel the light-space transform assigns to a world point.
float ShadowDepthAt(const CapturedShadowMap& map, const DirectionalShadowTransform& transform, const XMFLOAT3& world) {
    XMFLOAT3 p;
    XMStoreFloat3(&p, XMVector3TransformCoord(XMLoadFloat3(&world), XMLoadFloat4x4(&transform.viewProjection)));
    const auto x = static_cast<UINT>(std::floor((p.x * 0.5f + 0.5f) * static_cast<float>(map.width)));
    const auto y = static_cast<UINT>(std::floor((0.5f - p.y * 0.5f) * static_cast<float>(map.height)));
    Require(x < map.width && y < map.height, "world point inside the shadow map");
    return map.depth[static_cast<std::size_t>(y) * map.width + x];
}

DirectionalShadowTransform Transform(const FrameMatrices& frame) {
    return RequireValue(BuildDirectionalShadowMatrix({kLightX, kLightY, kLightZ}, frame, 40.0f, kShadowMapResolution));
}

float ExpectedDepth(const DirectionalShadowTransform& transform, const XMFLOAT3& world) {
    XMFLOAT3 p;
    XMStoreFloat3(&p, XMVector3TransformCoord(XMLoadFloat3(&world), XMLoadFloat4x4(&transform.viewProjection)));
    return p.z;
}

bool SameDepth(const CapturedShadowMap& a, const CapturedShadowMap& b) {
    return a.depth.size() == b.depth.size()
        && std::memcmp(a.depth.data(), b.depth.data(), a.depth.size() * sizeof(float)) == 0;
}

} // namespace

// ---------------------------------------------------------------------------------------------
// The depth pass
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(Shadow_TheDepthPassDrawsTheCastersIntoTheShadowMap) {
    Fixture f;
    const FrameMatrices frame = SceneFrame();
    const auto items = f.OneCube();
    static_cast<void>(Capture(items, frame, Lighting(true)));
    const CapturedShadowMap map = RendererTestAccess::CaptureShadowMap(f.renderer);
    RequireEqual(map.width, kShadowMapResolution, "the shadow map is the documented size");
    const DirectionalShadowTransform transform = Transform(frame);

    // Under the cube's top face centre the map holds the top face's depth, not the ground's.
    const XMFLOAT3 topCentre{0.0f, 2.75f, 0.0f};
    const float groundDepth = ShadowDepthAt(map, transform, {6.0f, 0.0f, -4.0f});
    RequireNear(groundDepth, ExpectedDepth(transform, {6.0f, 0.0f, -4.0f}), 1e-3, "the ground is in the map at its own depth");
    const float topDepth = ShadowDepthAt(map, transform, topCentre);
    RequireNear(topDepth, ExpectedDepth(transform, topCentre), 1e-3, "the cube's top face is in the map at its own depth");
    // The ground point on the same light ray as the top face centre is 2.75 units of height further along the
    // ray (2.75 * |direction| / |direction.y| = 2.92 world units): the map holds the nearer top face there.
    const XMFLOAT3 behindTheCube{0.3f * 2.75f, 0.0f, 0.2f * 2.75f};
    const float lightLength = std::sqrt(kLightX * kLightX + kLightY * kLightY + kLightZ * kLightZ);
    Require(topDepth < ExpectedDepth(transform, behindTheCube) - 0.005f, "and nearer to the light than the ground behind it");
    RequireNear(ExpectedDepth(transform, behindTheCube) - topDepth, 2.75 * lightLength / transform.depthRange, 2e-3,
        "by the distance along the light between the top face and the ground");

    // A texel the scene does not cover at all stays at the cleared depth: the pass clears first.
    const CapturedShadowMap& cleared = map;
    std::size_t untouched = 0;
    for (const float depth : cleared.depth) {
        untouched += depth == 1.0f ? 1 : 0;
    }
    Require(untouched > 0, "texels beyond the 100 x 100 ground keep the cleared depth");
}

HOLLOW_TEST(Shadow_InstancedBatchesAndSingleDrawsMakeTheSameShadowMap) {
    Fixture f;
    const FrameMatrices frame = SceneFrame();
    // Five cubes of different scale, rotation and place. The batched list has two runs of identical mesh and
    // material (three cubes, then two), i.e. two instanced draws whose instances sit at different offsets of the
    // frame's instance buffer; the other list alternates materials, so that every cube is drawn on its own.
    const std::array<XMMATRIX, 5> worlds{
        XMMatrixTranslation(0.0f, 2.0f, 0.0f),
        XMMatrixScaling(0.6f, 1.4f, 0.6f) * XMMatrixRotationY(0.7f) * XMMatrixTranslation(-3.0f, 1.5f, 2.0f),
        XMMatrixScaling(1.2f, 0.5f, 1.2f) * XMMatrixTranslation(3.5f, 1.0f, -2.0f),
        XMMatrixRotationX(0.4f) * XMMatrixRotationZ(0.3f) * XMMatrixTranslation(1.0f, 3.0f, 4.0f),
        XMMatrixScaling(0.8f, 0.8f, 2.0f) * XMMatrixRotationY(-0.5f) * XMMatrixTranslation(-4.5f, 2.2f, -3.0f)};

    std::vector<RenderItem> batched{Item(f.ground, f.groundMaterial)};
    std::vector<RenderItem> singles{Item(f.ground, f.groundMaterial)};
    for (std::size_t i = 0; i < worlds.size(); ++i) {
        batched.push_back(Item(f.cube, i < 3 ? f.cubeMaterial : f.otherCubeMaterial, worlds[i]));
        singles.push_back(Item(f.cube, i % 2 == 0 ? f.cubeMaterial : f.otherCubeMaterial, worlds[i]));
    }

    const CapturedFrame batchedFrame = Capture(batched, frame, Lighting(true));
    RequireEqual(RendererTestAccess::InstancedGroupCount(f.renderer), std::size_t{2}, "two instanced draws: three cubes and two cubes");
    RequireEqual(RendererTestAccess::DrawGroupCount(f.renderer), std::size_t{3}, "plus the ground");
    const CapturedShadowMap batchedMap = RendererTestAccess::CaptureShadowMap(f.renderer);

    const CapturedFrame singlesFrame = Capture(singles, frame, Lighting(true));
    RequireEqual(RendererTestAccess::InstancedGroupCount(f.renderer), std::size_t{0}, "alternating materials: no instancing");
    RequireEqual(RendererTestAccess::DrawGroupCount(f.renderer), std::size_t{6}, "six single draws");
    const CapturedShadowMap singlesMap = RendererTestAccess::CaptureShadowMap(f.renderer);

    Require(SameDepth(batchedMap, singlesMap), "the instanced shadow pass writes exactly the depths of the single draws");
    RequireEqual(DifferingPixels(batchedFrame, singlesFrame, 0), std::size_t{0}, "and the lit frames are identical");

    // Every cube really is in the map (each top-ish point is nearer to the light than the ground there).
    const DirectionalShadowTransform transform = Transform(frame);
    const std::array<XMFLOAT3, 5> centres{{{0.0f, 2.0f, 0.0f}, {-3.0f, 1.5f, 2.0f}, {3.5f, 1.0f, -2.0f}, {1.0f, 3.0f, 4.0f}, {-4.5f, 2.2f, -3.0f}}};
    for (const XMFLOAT3& centre : centres) {
        const float depth = ShadowDepthAt(batchedMap, transform, centre);
        Require(depth < ExpectedDepth(transform, {centre.x, 0.0f, centre.z}) - 0.002f,
            "a cube at (" + std::to_string(centre.x) + ", " + std::to_string(centre.z) + ") is in the shadow map");
    }
}

HOLLOW_TEST(Shadow_NonIndexedMeshesCastShadowsToo) {
    Fixture f;
    const FrameMatrices frame = SceneFrame();
    // A 2 x 2 sheet of two clockwise triangles (front face up), six vertices, no index buffer, 1.5 above the ground.
    const std::array<ColoredVertex, 6> sheet{{
        {{-1.0f, 0.0f, -1.0f}, {1, 1, 1, 1}, {0, 0}, {0, 1, 0}}, {{-1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {0, 1}, {0, 1, 0}},
        {{1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {1, 1}, {0, 1, 0}}, {{-1.0f, 0.0f, -1.0f}, {1, 1, 1, 1}, {0, 0}, {0, 1, 0}},
        {{1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {1, 1}, {0, 1, 0}}, {{1.0f, 0.0f, -1.0f}, {1, 1, 1, 1}, {1, 0}, {0, 1, 0}}}};
    const MeshHandle mesh = f.renderer.CreateMesh(f.renderer.CreateVertexBuffer(sheet));
    const MaterialHandle material = f.renderer.CreateMaterial({1, 1, 1, 1});
    const std::vector<RenderItem> items{Item(f.ground, f.groundMaterial),
        Item(mesh, material, XMMatrixTranslation(0.0f, 1.5f, 0.0f))};
    const CapturedFrame lit = Capture(items, frame, Lighting(true));
    RequireEqual(RendererTestAccess::InstancedGroupCount(f.renderer), std::size_t{0}, "a non-indexed mesh is never instanced");
    const CapturedShadowMap map = RendererTestAccess::CaptureShadowMap(f.renderer);
    const DirectionalShadowTransform transform = Transform(frame);
    const float sheetDepth = ShadowDepthAt(map, transform, {0.0f, 1.5f, 0.0f});
    Require(sheetDepth < ExpectedDepth(transform, {0.0f, 0.0f, 0.0f}) - 0.002f, "the sheet is in the shadow map");
    RequireNear(sheetDepth, ExpectedDepth(transform, {0.0f, 1.5f, 0.0f}), 1e-3, "at its own depth");

    // Its shadow falls 1.5 * (0.3, 0.2) = (0.45, 0.3) from the point below it.
    const orc::Vec3 umbra{0.45, 0.0, 0.3};
    RequirePixel(lit, static_cast<UINT>(ToScreen(frame, umbra).x), static_cast<UINT>(ToScreen(frame, umbra).y),
        Expected(orc::Shade(SceneOracle(false, false), f.GroundSurface(), umbra, {0, 1, 0})), 3,
        "the ground below the sheet receives ambient light only");
}

// ---------------------------------------------------------------------------------------------
// The color pass: shadowing, filtering, selectivity
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(Shadow_GroundInTheShadowIsAmbientOnlyAndGroundOutsideIsFullyLit) {
    Fixture f;
    const FrameMatrices frame = SceneFrame();
    const CapturedFrame shadowed = Capture(f.OneCube(), frame, Lighting(true));
    const orc::Scene sun = SceneOracle(true, false);
    const orc::Scene ambientOnly = SceneOracle(false, false);

    // The cube floats at (0, 2, 0) and the sun travels along (0.3, -1, 0.2): the shadow of its centre falls at
    // (0.6, 0, 0.4), and the whole shadow spans x in [-0.375, 1.575], z in [-0.5, 1.3].
    for (const orc::Vec3& point : {orc::Vec3{0.6, 0.0, 0.4}, orc::Vec3{0.2, 0.0, 0.0}, orc::Vec3{1.2, 0.0, 0.9}, orc::Vec3{1.4, 0.0, 0.1}}) {
        Require(!HiddenBehindTheCube(point), "probe (" + std::to_string(point.x) + ", " + std::to_string(point.z) + ") is not hidden behind the cube");
        const Screen screen = ToScreen(frame, point);
        RequirePixel(shadowed, static_cast<UINT>(screen.x), static_cast<UINT>(screen.y),
            Expected(orc::Shade(ambientOnly, f.GroundSurface(), point, {0, 1, 0})), 3,
            "ground in the shadow at (" + std::to_string(point.x) + ", " + std::to_string(point.z) + ")");
    }
    for (const orc::Vec3& point : {orc::Vec3{4.0, 0.0, -3.0}, orc::Vec3{-4.0, 0.0, 3.0}, orc::Vec3{3.0, 0.0, 3.0}, orc::Vec3{-2.5, 0.0, -2.0}, orc::Vec3{2.6, 0.0, 0.4}}) {
        const Screen screen = ToScreen(frame, point);
        RequirePixel(shadowed, static_cast<UINT>(screen.x), static_cast<UINT>(screen.y),
            Expected(orc::Shade(sun, f.GroundSurface(), point, {0, 1, 0})), 3,
            "lit ground at (" + std::to_string(point.x) + ", " + std::to_string(point.z) + ")");
    }
    const Rgba inShadow = GroundPixel(shadowed, frame, {0.6, 0.0, 0.4});
    const Rgba outside = GroundPixel(shadowed, frame, {4.0, 0.0, -3.0});
    Require(Luma(inShadow) * 2 < Luma(outside), "the shadow is clearly darker than the lit ground");
    Require(Luma(inShadow) > 0, "but ambient light still reaches it: a shadow is never black");
}

HOLLOW_TEST(Shadow_OnlyTheShadowCastingLightIsShadowedTheFillLightIsNot) {
    Fixture f;
    const FrameMatrices frame = SceneFrame();
    const CapturedFrame shadowed = Capture(f.OneCube(), frame, Lighting(true, true));
    const orc::Scene both = SceneOracle(true, true);
    const orc::Scene fillOnly = SceneOracle(false, true);
    const orc::Vec3 umbra{0.6, 0.0, 0.4};
    const orc::Vec3 lit{4.0, 0.0, -3.0};
    RequirePixel(shadowed, static_cast<UINT>(ToScreen(frame, umbra).x), static_cast<UINT>(ToScreen(frame, umbra).y),
        Expected(orc::Shade(fillOnly, f.GroundSurface(), umbra, {0, 1, 0})), 3,
        "in the sun's shadow the ground still gets ambient light and the fill light");
    RequirePixel(shadowed, static_cast<UINT>(ToScreen(frame, lit).x), static_cast<UINT>(ToScreen(frame, lit).y),
        Expected(orc::Shade(both, f.GroundSurface(), lit, {0, 1, 0})), 3, "outside the shadow it gets both lights");
}

HOLLOW_TEST(Shadow_PercentageCloserFilteringGivesASoftMonotonicEdge) {
    Fixture f;
    const FrameMatrices frame = SceneFrame();
    const CapturedFrame shadowed = Capture(f.OneCube(), frame, Lighting(true));
    // Walk across the shadow's right edge (at x = 1.575 for z = 0.4) in 1 cm steps and record each distinct pixel.
    const int darkest = Luma(GroundPixel(shadowed, frame, {0.6, 0.0, 0.4}));
    const int brightest = Luma(GroundPixel(shadowed, frame, {4.0, 0.0, -3.0}));
    std::vector<int> walk;
    int lastX = -1;
    int lastY = -1;
    for (int step = 0; step <= 80; ++step) {
        const Screen screen = ToScreen(frame, {1.2 + 0.01 * step * 1.0, 0.0, 0.4});
        const int x = static_cast<int>(screen.x);
        const int y = static_cast<int>(screen.y);
        if (x != lastX || y != lastY) {
            walk.push_back(Luma(PixelAt(shadowed, static_cast<UINT>(x), static_cast<UINT>(y))));
            lastX = x;
            lastY = y;
        }
    }
    Require(walk.front() <= darkest + 6, "the walk starts inside the shadow");
    Require(walk.back() >= brightest - 6, "and ends in full light");
    std::size_t intermediate = 0;
    for (const int value : walk) {
        if (value > darkest + (brightest - darkest) / 10 && value < brightest - (brightest - darkest) / 10) {
            ++intermediate;
        }
    }
    Require(intermediate >= 2, "the edge is filtered: pixels between shadow and light exist (" + std::to_string(intermediate) + ")");
    Require(intermediate <= 14, "and the edge is still crisp, a few texels wide (" + std::to_string(intermediate) + " pixels)");
    for (std::size_t i = 1; i < walk.size(); ++i) {
        Require(walk[i] >= walk[i - 1] - 4, "leaving the shadow the light only increases (step " + std::to_string(i) + ")");
    }
}

HOLLOW_TEST(Shadow_NothingOutsideTheShadowChangesNoAcneNoSelfShadowing) {
    Fixture f;
    const FrameMatrices frame = SceneFrame();
    const auto items = f.OneCube();
    const CapturedFrame off = Capture(items, frame, Lighting(false));
    const CapturedFrame on = Capture(items, frame, Lighting(true));

    // The screen area that can differ: the shadow on the ground (its world rectangle) plus the cube's own
    // silhouette, inflated by a few pixels for the filtered edge.
    double minX = 1e9, minY = 1e9, maxX = -1e9, maxY = -1e9;
    const auto include = [&](const orc::Vec3& world) {
        const Screen s = ToScreen(frame, world);
        minX = std::min(minX, s.x); minY = std::min(minY, s.y); maxX = std::max(maxX, s.x); maxY = std::max(maxY, s.y);
    };
    for (const double x : {-0.5, 1.7}) for (const double z : {-0.6, 1.4}) include({x, 0.0, z});
    for (const double x : {-0.75, 0.75}) for (const double y : {1.25, 2.75}) for (const double z : {-0.75, 0.75}) include({x, y, z});
    const double margin = 8.0;
    std::size_t outsideDifferences = 0;
    std::size_t insideDifferences = 0;
    for (UINT y = 0; y < on.height; ++y) {
        for (UINT x = 0; x < on.width; ++x) {
            if (Matches(PixelAt(on, x, y), PixelAt(off, x, y), 1)) {
                continue;
            }
            const bool inside = x >= minX - margin && x <= maxX + margin && y >= minY - margin && y <= maxY + margin;
            (inside ? insideDifferences : outsideDifferences) += 1;
        }
    }
    RequireEqual(outsideDifferences, std::size_t{0}, "every pixel away from the shadow is exactly what it is without shadows");
    Require(insideDifferences > 500, "while the shadow itself changes hundreds of pixels (" + std::to_string(insideDifferences) + ")");

    // Lit parts of the cube itself: its top face faces the sun and nothing is above it.
    for (const orc::Vec3& point : {orc::Vec3{0.0, 2.75, 0.0}, orc::Vec3{0.4, 2.75, -0.4}, orc::Vec3{-0.5, 2.75, 0.5}}) {
        const Screen s = ToScreen(frame, point);
        RequirePixel(on, static_cast<UINT>(s.x), static_cast<UINT>(s.y), PixelAt(off, static_cast<UINT>(s.x), static_cast<UINT>(s.y)), 1,
            "the cube's top face is not shadowed by itself");
    }
}

namespace {

struct Point2 {
    double x;
    double z;
};

// Convex hull of a point set (monotone chain), counter-clockwise.
std::vector<Point2> ConvexHull(std::vector<Point2> points) {
    std::sort(points.begin(), points.end(), [](const Point2& a, const Point2& b) { return a.x < b.x || (a.x == b.x && a.z < b.z); });
    const auto cross = [](const Point2& o, const Point2& a, const Point2& b) {
        return (a.x - o.x) * (b.z - o.z) - (a.z - o.z) * (b.x - o.x);
    };
    std::vector<Point2> hull(points.size() * 2);
    std::size_t count = 0;
    for (std::size_t i = 0; i < points.size(); ++i) {
        while (count >= 2 && cross(hull[count - 2], hull[count - 1], points[i]) <= 0.0) {
            --count;
        }
        hull[count++] = points[i];
    }
    const std::size_t lower = count + 1;
    for (std::size_t i = points.size() - 1; i > 0; --i) {
        while (count >= lower && cross(hull[count - 2], hull[count - 1], points[i - 1]) <= 0.0) {
            --count;
        }
        hull[count++] = points[i - 1];
    }
    hull.resize(count - 1);
    return hull;
}

// 0 inside the (counter-clockwise, convex) polygon, else the distance to its nearest edge.
double DistanceOutside(const std::vector<Point2>& hull, const Point2& p) {
    bool inside = true;
    double nearest = 1e30;
    for (std::size_t i = 0; i < hull.size(); ++i) {
        const Point2& a = hull[i];
        const Point2& b = hull[(i + 1) % hull.size()];
        if ((b.x - a.x) * (p.z - a.z) - (b.z - a.z) * (p.x - a.x) < 0.0) {
            inside = false;
        }
        const double lengthSquared = (b.x - a.x) * (b.x - a.x) + (b.z - a.z) * (b.z - a.z);
        const double t = lengthSquared > 0.0
            ? std::clamp(((p.x - a.x) * (b.x - a.x) + (p.z - a.z) * (b.z - a.z)) / lengthSquared, 0.0, 1.0) : 0.0;
        nearest = std::min(nearest, std::hypot(p.x - (a.x + t * (b.x - a.x)), p.z - (a.z + t * (b.z - a.z))));
    }
    return inside ? 0.0 : nearest;
}

} // namespace

HOLLOW_TEST(Shadow_AGrazingSunDoesNotMakeTheLitGroundSpeckle) {
    // A low sun (about 14 degrees above the horizon) is the worst case for self-shadowing: the ground is nearly
    // parallel to the light, so depth quantization and slope would put speckles of acne all over it if the biases
    // (depth bias of the shadow pass, constant bias, normal offset) did not work.
    Fixture f;
    const FrameMatrices frame = SceneFrame();
    const auto items = f.OneCube();
    const XMFLOAT3 grazing{1.0f, -0.25f, 0.3f};
    FrameLighting off = Lighting(false);
    FrameLighting on = Lighting(true);
    off.directionalLights[0].direction = grazing;
    on.directionalLights[0].direction = grazing;
    const CapturedFrame lit = Capture(items, frame, off);
    const CapturedFrame shadowed = Capture(items, frame, on);

    // The cube's shadow on the ground: its eight corners carried along the sun down to y = 0.
    std::vector<Point2> corners;
    for (const double x : {-0.75, 0.75}) {
        for (const double y : {1.25, 2.75}) {
            for (const double z : {-0.75, 0.75}) {
                const double travel = y / -grazing.y;
                corners.push_back({x + travel * grazing.x, z + travel * grazing.z});
            }
        }
    }
    const std::vector<Point2> shadow = ConvexHull(corners);

    std::size_t probes = 0;
    std::size_t speckled = 0;
    for (double x = -9.0; x <= 13.0; x += 0.5) {
        for (double z = -8.0; z <= 11.0; z += 0.5) {
            if (DistanceOutside(shadow, {x, z}) < 0.6 || HiddenBehindTheCube({x, 0.0, z})) {
                continue; // in or near the shadow, or the pixel shows the cube
            }
            const Screen screen = ToScreen(frame, {x, 0.0, z});
            if (screen.x < 0 || screen.y < 0 || screen.x >= kTargetWidth || screen.y >= kTargetHeight) {
                continue;
            }
            ++probes;
            if (!Matches(PixelAt(shadowed, static_cast<UINT>(screen.x), static_cast<UINT>(screen.y)),
                    PixelAt(lit, static_cast<UINT>(screen.x), static_cast<UINT>(screen.y)), 1)) {
                ++speckled;
            }
        }
    }
    Require(probes > 400, "enough ground probes were checked (" + std::to_string(probes) + ")");
    RequireEqual(speckled, std::size_t{0}, "no probe of lit ground differs from the unshadowed frame");
    // The long shadow itself is there: 8 units to the side of the cube, along the sun, the ground gets ambient light only.
    const orc::Vec3 behind{8.0, 0.0, 2.7};
    Require(DistanceOutside(shadow, {behind.x, behind.z}) == 0.0, "precondition: the probe lies inside the shadow polygon");
    Require(!HiddenBehindTheCube(behind), "and is visible");
    const Screen screen = ToScreen(frame, behind);
    RequirePixel(shadowed, static_cast<UINT>(screen.x), static_cast<UINT>(screen.y),
        Expected(orc::Shade(SceneOracle(false, false), f.GroundSurface(), behind, {0, 1, 0})), 3,
        "the low sun's long shadow leaves the ground behind the cube with ambient light only");
}

namespace {

// A 2 x 2 horizontal sheet at y = 0 (local), two clockwise triangles facing up, six vertices and no index buffer.
MeshHandle MakeSheet(D3D11Renderer& renderer) {
    const std::array<ColoredVertex, 6> sheet{{
        {{-1.0f, 0.0f, -1.0f}, {1, 1, 1, 1}, {0, 0}, {0, 1, 0}}, {{-1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {0, 1}, {0, 1, 0}},
        {{1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {1, 1}, {0, 1, 0}}, {{-1.0f, 0.0f, -1.0f}, {1, 1, 1, 1}, {0, 0}, {0, 1, 0}},
        {{1.0f, 0.0f, 1.0f}, {1, 1, 1, 1}, {1, 1}, {0, 1, 0}}, {{1.0f, 0.0f, -1.0f}, {1, 1, 1, 1}, {1, 0}, {0, 1, 0}}}};
    return renderer.CreateMesh(renderer.CreateVertexBuffer(sheet));
}

} // namespace

HOLLOW_TEST(Shadow_TheShadowedLightLosesItsHighlightToo) {
    // A glossy ground and a sun whose mirror reflection reaches the camera at P = (-2.667, 0, 4.333): without
    // shadows P shows a bright highlight; a cube placed between P and the sun must remove it (specular, not only
    // diffuse, of light 0 is shadowed).
    Fixture f;
    const FrameMatrices frame = SceneFrame();
    const XMFLOAT3 sun{0.1f, -0.6f, -0.8f};
    FrameLighting on = Lighting(true);
    on.directionalLights[0].direction = sun;
    FrameLighting off = on;
    off.shadow.enabled = false;
    const MaterialHandle glossy = f.renderer.CreateMaterial(f.groundBase, {}, {}, SpecularParams{1.0f, 32.0f});
    const std::vector<RenderItem> items{Item(f.ground, glossy), Item(f.cube, f.cubeMaterial, XMMatrixTranslation(-3.0f, 2.0f, 7.0f))};
    // The mirror point: eye - s * (sun reflected on the ground), with s = eye.y / 0.6.
    const orc::Vec3 peak{-1.0 - 10.0 / 0.6 * 0.1, 0.0, -9.0 + 10.0 / 0.6 * 0.8};
    const Screen screen = ToScreen(frame, peak);
    const CapturedFrame lit = Capture(items, frame, off);
    const CapturedFrame shadowed = Capture(items, frame, on);
    const Rgba highlight = PixelAt(lit, static_cast<UINT>(screen.x), static_cast<UINT>(screen.y));
    Require(Luma(highlight) > 700, "precondition: without shadows the sun's highlight is at P (" + Describe(highlight) + ")");
    RequirePixel(shadowed, static_cast<UINT>(screen.x), static_cast<UINT>(screen.y),
        Expected(orc::Shade(SceneOracle(false, false), f.GroundSurface(), peak, {0, 1, 0})), 3,
        "in the cube's shadow the highlight is gone too: ambient light only");
}

HOLLOW_TEST(Shadow_TheDepthBiasSettingIsTheOneUsedAndTooMuchDetachesTheShadow) {
    // A thin sheet 0.5 above the ground: along the sun the ground is about 0.53 units behind it. A depth bias of
    // 0.3 units keeps the ground under the sheet shadowed; 0.9 units pushes the comparison in front of the sheet
    // and the shadow detaches (peter-panning) - the documented effect of the setting.
    Fixture f;
    FrameMatrices frame;
    XMStoreFloat4x4(&frame.view, XMMatrixLookAtLH(XMVectorSet(4.0f, 3.0f, 0.1f, 1.0f), XMVectorSet(1.1f, 0.0f, 0.1f, 1.0f),
        XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f)));
    XMStoreFloat4x4(&frame.projection, XMMatrixPerspectiveFovLH(XM_PI / 3.0f,
        static_cast<float>(kTargetWidth) / static_cast<float>(kTargetHeight), 0.1f, 100.0f));
    const MeshHandle sheet = MakeSheet(f.renderer);
    const std::vector<RenderItem> items{Item(f.ground, f.groundMaterial), Item(sheet, f.cubeMaterial, XMMatrixTranslation(0.0f, 0.5f, 0.0f))};
    const orc::Vec3 probe{0.9, 0.0, 0.1};
    const Screen screen = ToScreen(frame, probe);
    const auto pixelWithBias = [&](float bias) {
        FrameLighting lighting = Lighting(true);
        lighting.shadow.depthBias = bias;
        return PixelAt(Capture(items, frame, lighting), static_cast<UINT>(screen.x), static_cast<UINT>(screen.y));
    };
    const Rgba ambientOnly = Expected(orc::Shade(SceneOracle(false, false), f.GroundSurface(), probe, {0, 1, 0}));
    const Rgba fullSun = Expected(orc::Shade(SceneOracle(true, false), f.GroundSurface(), probe, {0, 1, 0}));
    const Rgba modestBias = pixelWithBias(0.3f);
    const Rgba hugeBias = pixelWithBias(0.9f);
    Require(Matches(modestBias, ambientOnly, 3),
        "bias 0.3: the ground under the sheet is in shadow " + Describe(modestBias) + " vs " + Describe(ambientOnly));
    Require(Matches(hugeBias, fullSun, 3),
        "bias 0.9: the shadow has detached, the ground is lit " + Describe(hugeBias) + " vs " + Describe(fullSun));
}

HOLLOW_TEST(Shadow_AdjacentNonIndexedItemsAreNeverInstancedAndAllCast) {
    Fixture f;
    const FrameMatrices frame = SceneFrame();
    const MeshHandle sheet = MakeSheet(f.renderer);
    const MaterialHandle material = f.renderer.CreateMaterial({1, 1, 1, 1});
    // Two adjacent items with the same mesh and material, which would form an instanced batch if they were indexed.
    const std::vector<RenderItem> items{Item(f.ground, f.groundMaterial),
        Item(sheet, material, XMMatrixTranslation(-2.0f, 1.5f, 0.0f)), Item(sheet, material, XMMatrixTranslation(2.5f, 1.0f, 1.0f))};
    static_cast<void>(Capture(items, frame, Lighting(true)));
    RequireEqual(RendererTestAccess::InstancedGroupCount(f.renderer), std::size_t{0}, "a non-indexed batch is drawn item by item");
    RequireEqual(RendererTestAccess::DrawGroupCount(f.renderer), std::size_t{2}, "the ground and one group of two sheets");
    const CapturedShadowMap map = RendererTestAccess::CaptureShadowMap(f.renderer);
    const DirectionalShadowTransform transform = Transform(frame);
    for (const XMFLOAT3& centre : {XMFLOAT3{-2.0f, 1.5f, 0.0f}, XMFLOAT3{2.5f, 1.0f, 1.0f}}) {
        RequireNear(ShadowDepthAt(map, transform, centre), ExpectedDepth(transform, centre), 1e-3,
            "the sheet at (" + std::to_string(centre.x) + ", " + std::to_string(centre.z) + ") is in the shadow map at its depth");
    }
}

HOLLOW_TEST(Shadow_ATallCasterFarTowardTheLightStillCastsItsShadow) {
    // A 6 x 40 x 6 tower stands 25 units from the receiver on the sun's side, further than the margin the light
    // volume keeps toward the light (two radii of a 10 unit shadow distance). Its part nearer than the volume's
    // near plane must be clamped to depth 0 (still occluding), not clipped away.
    Fixture f;
    FrameMatrices frame;
    XMStoreFloat4x4(&frame.view, XMMatrixLookAtLH(XMVectorSet(0.0f, 4.0f, -7.0f, 1.0f), XMVectorSet(0.0f, 0.0f, 2.0f, 1.0f),
        XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f)));
    XMStoreFloat4x4(&frame.projection, XMMatrixPerspectiveFovLH(XM_PI / 3.0f,
        static_cast<float>(kTargetWidth) / static_cast<float>(kTargetHeight), 0.1f, 100.0f));
    const XMFLOAT3 sun{0.8f, -0.42f, 0.4f};
    FrameLighting on = Lighting(true);
    on.directionalLights[0].direction = sun;
    on.shadow.maxDistance = 10.0f;
    FrameLighting off = on;
    off.shadow.enabled = false;
    const std::vector<RenderItem> items{Item(f.ground, f.groundMaterial),
        Item(f.cube, f.cubeMaterial, XMMatrixScaling(4.0f, 26.667f, 4.0f) * XMMatrixTranslation(-22.9f, 20.0f, -9.4f))};

    // The light matrix the renderer itself prepares for this frame (so a renderer that ignored maxDistance = 10
    // would not exercise the clamp and would be caught here).
    const FrameConstants prepared = RendererTestAccess::PrepareFrameConstants(frame, on);
    DirectionalShadowTransform transform;
    transform.viewProjection = prepared.shadowViewProjection;
    Require(prepared.shadowParams.x == 1.0f, "precondition: the frame has a shadow map");
    Require(ExpectedDepth(transform, {-22.9f, 12.0f, -9.4f}) < -0.05f,
        "precondition: the part of the tower that shadows the probe lies in front of the light volume's near plane");

    const CapturedFrame lit = Capture(items, frame, off);
    const CapturedFrame shadowed = Capture(items, frame, on);
    const orc::Vec3 probe{0.0, 0.0, 2.0}; // the tower's shadow falls here: the sun travels 22.9 along x and 11.4 along z from its height 12 part
    const Screen screen = ToScreen(frame, probe);
    const orc::Vec3 sunDirection{sun.x, sun.y, sun.z};
    RequirePixel(lit, static_cast<UINT>(screen.x), static_cast<UINT>(screen.y),
        Expected(orc::Shade(SceneOracle(true, false, sunDirection), f.GroundSurface(), probe, {0, 1, 0})), 3, "unshadowed: full sun");
    RequirePixel(shadowed, static_cast<UINT>(screen.x), static_cast<UINT>(screen.y),
        Expected(orc::Shade(SceneOracle(false, false, sunDirection), f.GroundSurface(), probe, {0, 1, 0})), 3,
        "shadowed by the distant tower: ambient light only");
    Require(DifferingPixels(lit, shadowed, 0) > 50000, "the tower's shadow covers a large part of the picture");
}

HOLLOW_TEST(Shadow_SurfacesBeyondTheShadowMapsDepthRangeAreLitNotShadowed) {
    // A plane far below everything else lies behind the far end of the shadow map's depth range: the comparison
    // value would exceed 1 there, and a naive comparison against the cleared map (1.0) would call it shadowed.
    Fixture f;
    FrameMatrices frame;
    XMStoreFloat4x4(&frame.view, XMMatrixLookAtLH(XMVectorSet(0.0f, 10.0f, 0.0f, 1.0f), XMVectorSet(0.0f, 0.0f, 0.5f, 1.0f),
        XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f)));
    XMStoreFloat4x4(&frame.projection, XMMatrixPerspectiveFovLH(XM_PI / 3.0f,
        static_cast<float>(kTargetWidth) / static_cast<float>(kTargetHeight), 0.1f, 100.0f));
    const std::vector<RenderItem> items{Item(f.ground, f.groundMaterial, XMMatrixTranslation(0.0f, -85.0f, 0.0f))};
    const CapturedFrame lit = Capture(items, frame, Lighting(false));
    const CapturedFrame shadowed = Capture(items, frame, Lighting(true));
    const DirectionalShadowTransform transform = RequireValue(
        BuildDirectionalShadowMatrix({kLightX, kLightY, kLightZ}, frame, 40.0f, kShadowMapResolution));
    Require(ExpectedDepth(transform, {0.0f, -85.0f, 0.0f}) > 1.0f, "precondition: the plane is beyond the end of the depth range");
    // The plane really is what the picture shows (and it is lit, not black).
    Require(Luma(PixelAt(lit, kTargetWidth / 2, kTargetHeight / 2)) > 150, "the far plane is visible and lit");
    RequireEqual(DifferingPixels(shadowed, lit, 0), std::size_t{0}, "beyond the depth range nothing is shadowed");
}

// ---------------------------------------------------------------------------------------------
// Fallbacks and state
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(Shadow_FramesWithoutShadowsDoNotRunTheDepthPassAndLookExactlyAsBefore) {
    Fixture f;
    const FrameMatrices frame = SceneFrame();
    const auto items = f.OneCube();
    const CapturedFrame baseline = Capture(items, frame, Lighting(false));
    static_cast<void>(Capture(items, frame, Lighting(true)));
    const CapturedShadowMap drawn = RendererTestAccess::CaptureShadowMap(f.renderer);

    // Shadows switched off after a shadowed frame: no residual state, and the shadow map is not touched.
    const CapturedFrame off = Capture(items, frame, Lighting(false));
    RequireEqual(DifferingPixels(off, baseline, 0), std::size_t{0}, "a frame without shadows after a shadowed one is unchanged");
    Require(SameDepth(RendererTestAccess::CaptureShadowMap(f.renderer), drawn), "and no depth pass ran for it");

    // Enabled, but no directional light: deterministic fallback to no shadows.
    FrameLighting noLight = Lighting(true);
    noLight.directionalLightCount = 0;
    FrameLighting noLightOff = noLight;
    noLightOff.shadow.enabled = false;
    RequireEqual(DifferingPixels(Capture(items, frame, noLight), Capture(items, frame, noLightOff), 0), std::size_t{0},
        "shadows enabled without any light: the frame equals the one with shadows off");
    Require(SameDepth(RendererTestAccess::CaptureShadowMap(f.renderer), drawn), "and the depth pass was skipped");

    // Enabled, but an orthographic projection (cannot be fitted): lit without shadows.
    FrameMatrices orthographic = frame;
    XMStoreFloat4x4(&orthographic.projection, XMMatrixOrthographicLH(16.0f, 12.0f, 0.1f, 60.0f));
    RequireEqual(DifferingPixels(Capture(items, orthographic, Lighting(true)), Capture(items, orthographic, Lighting(false)), 0),
        std::size_t{0}, "an unusable projection falls back to no shadows");
    Require(SameDepth(RendererTestAccess::CaptureShadowMap(f.renderer), drawn), "without a depth pass");
}

HOLLOW_TEST(Shadow_RendererWithoutShadowResourcesStillRendersAndRecovers) {
    Fixture f;
    const FrameMatrices frame = SceneFrame();
    const auto items = f.OneCube();
    const CapturedFrame withShadows = Capture(items, frame, Lighting(true));
    const CapturedFrame withoutShadows = Capture(items, frame, Lighting(false));
    Require(DifferingPixels(withShadows, withoutShadows, 1) > 500, "precondition: the shadow is visible");

    bool layerPresent = false;
    static_cast<void>(RendererTestAccess::TakeDebugMessages(f.renderer, layerPresent)); // forget earlier messages
    RendererTestAccess::DestroyShadowResources(f.renderer);
    struct Restore {
        D3D11Renderer& renderer;
        ~Restore() {
            if (!RendererTestAccess::ShadowsAvailable(renderer)) {
                RendererTestAccess::CreateShadowResources(renderer);
            }
        }
    } restore{f.renderer};
    Require(!RendererTestAccess::ShadowsAvailable(f.renderer), "the resources are gone");
    const CapturedFrame fallback = Capture(items, frame, Lighting(true));
    RequireEqual(DifferingPixels(fallback, withoutShadows, 0), std::size_t{0}, "asked for shadows without resources: lit as without them");
    const PipelineSnapshot snapshot = RendererTestAccess::Snapshot(f.renderer);
    Require(!snapshot.shadowMapBoundAsInput, "and nothing is left bound");
    // The lit shader declares its comparison sampler in every frame: a valid one must be bound even without shadow
    // resources, or the debug layer reports an error on every draw.
    const std::vector<std::string> fallbackMessages = RendererTestAccess::TakeDebugMessages(f.renderer, layerPresent);
    std::string all;
    for (const std::string& message : fallbackMessages) {
        all += message + " | ";
    }
    Require(fallbackMessages.empty(), "the fallback frames leave the debug layer silent: " + all);

    RendererTestAccess::CreateShadowResources(f.renderer);
    Require(RendererTestAccess::ShadowsAvailable(f.renderer), "recreated");
    const CapturedFrame again = Capture(items, frame, Lighting(true));
    RequireEqual(DifferingPixels(again, withShadows, 0), std::size_t{0}, "after recreation the shadows are back, pixel for pixel");
}

HOLLOW_TEST(Shadow_NoBindingHazardsAndNoDebugLayerMessagesAfterShadowedFrames) {
    Fixture f;
    const FrameMatrices frame = SceneFrame();
    const auto items = f.OneCube();
    bool layerPresent = false;
    static_cast<void>(RendererTestAccess::TakeDebugMessages(f.renderer, layerPresent)); // forget earlier messages

    // Shadowed, plain, shadowed, plain: the shadow map alternates between depth target and shader input.
    for (int round = 0; round < 3; ++round) {
        static_cast<void>(Capture(items, frame, Lighting(true)));
        PipelineSnapshot snapshot = RendererTestAccess::Snapshot(f.renderer);
        Require(!snapshot.shadowMapBoundAsInput, "after a shadowed frame the shadow map is not bound as an input");
        Require(snapshot.backBufferBound && snapshot.mainDepthBound, "the back buffer and the ordinary depth buffer are bound again");
        RequireEqual(snapshot.viewportWidth, kTargetWidth, "the viewport is the render target's width, not the shadow map's");
        RequireEqual(snapshot.viewportHeight, kTargetHeight, "and its height");
        static_cast<void>(Capture(items, frame, Lighting(false)));
        snapshot = RendererTestAccess::Snapshot(f.renderer);
        Require(!snapshot.shadowMapBoundAsInput && snapshot.backBufferBound && snapshot.mainDepthBound, "same after a plain frame");
    }
    // The public path (validation, shadow pass, color pass, present); a hidden or occluded window may skip the draw.
    // Only frames that RenderFrame really drew count: the window is shown and raised first, and the test fails
    // rather than passing vacuously if no frame could be presented.
    SDL_ShowWindow(Gpu().WindowHandle());
    SDL_RestoreWindow(Gpu().WindowHandle());
    SDL_RaiseWindow(Gpu().WindowHandle());
    int presented = 0;
    for (int attempt = 0; attempt < 120 && presented < 5; ++attempt) {
        SDL_PumpEvents();
        if (f.renderer.RenderFrame(kClearColor, items, frame, Lighting(true))) {
            ++presented;
        } else {
            SDL_Delay(16);
        }
    }
    Require(presented > 0, "the public RenderFrame path presented at least one shadowed frame (" + std::to_string(presented) + ")");
    const std::vector<std::string> messages = RendererTestAccess::TakeDebugMessages(f.renderer, layerPresent);
    std::string all;
    for (const std::string& message : messages) {
        all += message + " | ";
    }
    Require(messages.empty(), std::string("the Direct3D debug layer reported: ") + all);
    // Without the debug layer (a Release build, a machine without the SDK layers) the claim above is unchecked.
    if (!layerPresent) {
        std::cout << "  note  Shadow_NoBindingHazards...: no Direct3D debug layer on this device; the message check did not run\n";
    }
}

HOLLOW_TEST(Shadow_SurvivesAResizeOfTheBackBuffer) {
    Fixture f;
    const UINT smallWidth = 640;
    const UINT smallHeight = 360;
    const FrameMatrices reduced = SceneFrame(smallWidth, smallHeight);
    const auto items = f.OneCube();
    bool layerPresent = false;
    static_cast<void>(RendererTestAccess::TakeDebugMessages(f.renderer, layerPresent));

    RendererTestAccess::Resize(f.renderer, smallWidth, smallHeight);
    struct Restore {
        D3D11Renderer& renderer;
        ~Restore() { RendererTestAccess::Resize(renderer, kTargetWidth, kTargetHeight); }
    } restore{f.renderer};
    const CapturedFrame shadowed = RendererTestAccess::Capture(f.renderer, kClearColor, items, reduced, Lighting(true));
    RequireEqual(shadowed.width, smallWidth, "the frame has the new size");
    const PipelineSnapshot snapshot = RendererTestAccess::Snapshot(f.renderer);
    RequireEqual(snapshot.viewportWidth, smallWidth, "the color pass uses the new viewport");
    RequireEqual(snapshot.viewportHeight, smallHeight, "in both directions");
    Require(!snapshot.shadowMapBoundAsInput && snapshot.backBufferBound && snapshot.mainDepthBound, "state is clean");

    const orc::Vec3 umbra{0.6, 0.0, 0.4};
    const orc::Vec3 lit{4.0, 0.0, -3.0};
    RequirePixel(shadowed, static_cast<UINT>(ToScreen(reduced, umbra, smallWidth, smallHeight).x),
        static_cast<UINT>(ToScreen(reduced, umbra, smallWidth, smallHeight).y),
        Expected(orc::Shade(SceneOracle(false, false), f.GroundSurface(), umbra, {0, 1, 0})), 3, "shadow after the resize");
    RequirePixel(shadowed, static_cast<UINT>(ToScreen(reduced, lit, smallWidth, smallHeight).x),
        static_cast<UINT>(ToScreen(reduced, lit, smallWidth, smallHeight).y),
        Expected(orc::Shade(SceneOracle(true, false), f.GroundSurface(), lit, {0, 1, 0})), 3, "light after the resize");
    Require(RendererTestAccess::TakeDebugMessages(f.renderer, layerPresent).empty(), "no debug layer message after the resize");
}

int main(int argc, char* argv[]) {
    return RunGpuSuite("HollowShadowRenderTests", argc, argv);
}
