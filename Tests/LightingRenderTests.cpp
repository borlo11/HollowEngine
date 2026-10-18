// GPU tests of the lighting pipeline. Every expectation is computed on the CPU by the independent
// reference in LightingOracle.h (double precision, written from the formulas) and compared with
// the pixel the Direct3D 11 pipeline really rendered into its render target.
//
// Most cases draw screen-aligned quads with identity matrices, where world space equals normalized
// device coordinates and the camera sits at the origin looking along +Z; a quad's front face then
// points back at the camera, i.e. its normal is (0, 0, -1). That makes the world position behind
// every pixel exact (see WorldAtPixel), which the specular term depends on. Quads carry arbitrary
// vertex normals so that each case can pick the lighting situation it wants.

#include "Game/CubeGeometry.h"
#include "Game/SceneGeometry.h"

#include "GpuTestSupport.h"
#include "LightingOracle.h"

#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

using namespace hollow;
using namespace hollow::test;
namespace orc = hollow::test::oracle;

namespace {

constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();
constexpr float kInf = std::numeric_limits<float>::infinity();
constexpr double kPi = 3.14159265358979323846;

// ---- scene description shared by the engine and the oracle ----------------------------------

struct SceneSpec {
    DirectX::XMFLOAT3 ambientColor{0.0f, 0.0f, 0.0f};
    float ambientIntensity = 0.0f;
    std::vector<DirectionalLight> lights;
};

FrameLighting ToFrameLighting(const SceneSpec& spec) {
    FrameLighting lighting;
    lighting.ambientColor = spec.ambientColor;
    lighting.ambientIntensity = spec.ambientIntensity;
    Require(spec.lights.size() <= kMaxDirectionalLights, "test scene has too many lights");
    for (std::size_t i = 0; i < spec.lights.size(); ++i) {
        lighting.directionalLights[i] = spec.lights[i];
    }
    lighting.directionalLightCount = static_cast<std::uint32_t>(spec.lights.size());
    return lighting;
}

orc::Scene ToOracle(const SceneSpec& spec, orc::Vec3 camera = {}) {
    orc::Scene scene;
    scene.ambientColor = {spec.ambientColor.x, spec.ambientColor.y, spec.ambientColor.z};
    scene.ambientIntensity = spec.ambientIntensity;
    scene.camera = camera;
    for (const DirectionalLight& light : spec.lights) {
        scene.lights.push_back({{light.direction.x, light.direction.y, light.direction.z},
            {light.color.x, light.color.y, light.color.z}, light.intensity});
    }
    return scene;
}

DirectionalLight Light(float dx, float dy, float dz, DirectX::XMFLOAT3 color = {1.0f, 1.0f, 1.0f},
        float intensity = 1.0f) {
    return DirectionalLight{{dx, dy, dz}, color, intensity};
}

// ---- drawing helpers -------------------------------------------------------------------------

RenderItem Item(const MeshHandle& mesh, const MaterialHandle& material,
        const DirectX::XMMATRIX& world = DirectX::XMMatrixIdentity()) {
    RenderItem item;
    item.mesh = mesh;
    item.material = material;
    DirectX::XMStoreFloat4x4(&item.world, world);
    return item;
}

MaterialHandle MakeMaterial(SpecularParams specular = {}, DirectX::XMFLOAT4 baseColor = {1.0f, 1.0f, 1.0f, 1.0f}) {
    return Gpu().Renderer().CreateMaterial(baseColor, {}, {}, specular);
}

MeshHandle MakeMesh(std::span<const ColoredVertex> vertices, std::span<const std::uint32_t> indices) {
    D3D11Renderer& renderer = Gpu().Renderer();
    return renderer.CreateMesh(renderer.CreateVertexBuffer(vertices), renderer.CreateIndexBuffer(indices));
}

// A quad covering the pixels [x0, x1) x [y0, y1) of the 800x600 target.
Quad QuadAtPixels(UINT x0, UINT y0, UINT x1, UINT y1, float depth = 0.5f) {
    Quad quad;
    quad.left = static_cast<float>(x0) / 400.0f - 1.0f;
    quad.right = static_cast<float>(x1) / 400.0f - 1.0f;
    quad.top = 1.0f - static_cast<float>(y0) / 300.0f;
    quad.bottom = 1.0f - static_cast<float>(y1) / 300.0f;
    quad.depth = depth;
    return quad;
}

Quad FullScreenQuad(float depth = 0.5f) {
    Quad quad;
    quad.left = -1.0f;
    quad.right = 1.0f;
    quad.top = 1.0f;
    quad.bottom = -1.0f;
    quad.depth = depth;
    return quad;
}

// World-space point behind the center of pixel (x, y) when view, projection and world are the
// identity: the normalized device coordinates, at the quad's depth.
orc::Vec3 WorldAtPixel(UINT x, UINT y, double depth) {
    return {(static_cast<double>(x) + 0.5) / 400.0 - 1.0, 1.0 - (static_cast<double>(y) + 0.5) / 300.0, depth};
}

Rgba ToRgba(const orc::Vec3& displayColor, int alpha = 255) {
    const auto bytes = orc::To8Bit(displayColor);
    return {bytes[0], bytes[1], bytes[2], alpha};
}

orc::Vec3 V(const std::array<float, 3>& a) { return {a[0], a[1], a[2]}; }

// Compares pixel (x, y) with the oracle's shading of an identity-matrix quad point.
void RequireShaded(const CapturedFrame& frame, UINT x, UINT y, const orc::Scene& scene,
        const orc::Surface& surface, const orc::Vec3& normal, double depth, int tolerance,
        const std::string& label, std::source_location location = std::source_location::current()) {
    const Rgba expected = ToRgba(orc::Shade(scene, surface, WorldAtPixel(x, y, depth), normal));
    RequirePixel(frame, x, y, expected, tolerance, label, location);
}

// Reference normal transform: n * inverse-transpose(upper 3x3), computed with DirectXMath's own
// matrix inverse (the engine uses its own cofactor code).
orc::Vec3 ReferenceWorldNormal(const DirectX::XMMATRIX& world, const orc::Vec3& objectNormal) {
    using namespace DirectX;
    XMMATRIX linear = world;
    linear.r[3] = XMVectorSet(0.0f, 0.0f, 0.0f, 1.0f);
    const XMMATRIX inverseTranspose = XMMatrixTranspose(XMMatrixInverse(nullptr, linear));
    const XMVECTOR transformed = XMVector3TransformNormal(XMVectorSet(static_cast<float>(objectNormal.x),
        static_cast<float>(objectNormal.y), static_cast<float>(objectNormal.z), 0.0f), inverseTranspose);
    return {XMVectorGetX(transformed), XMVectorGetY(transformed), XMVectorGetZ(transformed)};
}

orc::Vec3 TransformPoint(const DirectX::XMMATRIX& world, const orc::Vec3& point) {
    using namespace DirectX;
    const XMVECTOR transformed = XMVector3Transform(XMVectorSet(static_cast<float>(point.x),
        static_cast<float>(point.y), static_cast<float>(point.z), 1.0f), world);
    return {XMVectorGetX(transformed), XMVectorGetY(transformed), XMVectorGetZ(transformed)};
}

struct ProjectedPixel {
    UINT x;
    UINT y;
};

ProjectedPixel ProjectToPixel(const FrameMatrices& frame, const orc::Vec3& world) {
    using namespace DirectX;
    const XMVECTOR clip = XMVector3TransformCoord(XMVectorSet(static_cast<float>(world.x),
        static_cast<float>(world.y), static_cast<float>(world.z), 1.0f),
        XMLoadFloat4x4(&frame.view) * XMLoadFloat4x4(&frame.projection));
    Require(std::abs(XMVectorGetX(clip)) < 1.0f && std::abs(XMVectorGetY(clip)) < 1.0f
            && XMVectorGetZ(clip) > 0.0f && XMVectorGetZ(clip) < 1.0f,
        "probe point lies inside the view");
    return {static_cast<UINT>((XMVectorGetX(clip) + 1.0f) * 0.5f * static_cast<float>(kTargetWidth)),
        static_cast<UINT>((1.0f - XMVectorGetY(clip)) * 0.5f * static_cast<float>(kTargetHeight))};
}

// ---- reusable scenes -------------------------------------------------------------------------

// A light that travels along +Z, i.e. straight at a viewer sitting at the origin of an identity
// view: it lights a surface with normal (0, 0, -1) at full strength.
SceneSpec HeadOnLight(float intensity = 1.0f, DirectX::XMFLOAT3 color = {1.0f, 1.0f, 1.0f}) {
    SceneSpec spec;
    spec.lights.push_back(Light(0.0f, 0.0f, 1.0f, color, intensity));
    return spec;
}

// The highlight of a full-screen quad (normal (0, 0, -1)) seen from `camera` peaks where the half
// vector equals the normal, i.e. at `peak` (a point of the quad, relative to the camera) when the
// light is the mirror reflection of the view vector there. Returns that light's travel direction.
orc::Vec3 MirrorLightTravel(const orc::Vec3& peakRelativeToCamera) {
    const orc::Vec3 normal{0.0, 0.0, -1.0};
    const orc::Vec3 toViewer = orc::Normalize(peakRelativeToCamera * -1.0);
    const orc::Vec3 toLight = normal * (2.0 * orc::Dot(normal, toViewer)) - toViewer;
    return toLight * -1.0;
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Ambient, diffuse, color and intensity
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(Lighting_DefaultFrameShowsTheAuthoredColorsWhateverTheNormals) {
    D3D11Renderer& renderer = Gpu().Renderer();
    (void)renderer;
    Quad tilted = QuadAtPixels(100, 100, 300, 300);
    tilted.color = {0.8f, 0.4f, 0.2f, 1.0f};
    tilted.normal = {0.6f, 0.0f, -0.8f};
    Quad broken = QuadAtPixels(400, 100, 600, 300);
    broken.color = {0.8f, 0.4f, 0.2f, 1.0f};
    broken.normal = {kNaN, 0.0f, 0.0f};
    const std::array<RenderItem, 2> items{{Item(MakeQuadMesh(Gpu().Renderer(), tilted), {}),
        Item(MakeQuadMesh(Gpu().Renderer(), broken), {})}};

    // The default FrameLighting is "white ambient, no lights": nothing about the normals matters.
    const CapturedFrame implicit = Gpu().Capture(items);
    const CapturedFrame explicitDefault = Gpu().Capture(items, {}, FrameLighting{});
    for (const CapturedFrame* frame : {&implicit, &explicitDefault}) {
        RequirePixel(*frame, 200, 200, {204, 102, 51, 255}, 1, "oblique normal, default lighting");
        RequirePixel(*frame, 500, 200, {204, 102, 51, 255}, 1, "NaN normal, default lighting");
    }
}

HOLLOW_TEST(Lighting_AmbientLightScalesTheAlbedoInLinearLight) {
    SceneSpec spec;
    spec.ambientColor = {0.5f, 0.5f, 0.5f};
    spec.ambientIntensity = 0.5f;
    Quad quad = QuadAtPixels(100, 100, 700, 500);
    quad.color = {0.8f, 0.6f, 0.4f, 1.0f};
    const std::array<RenderItem, 1> items{{Item(MakeQuadMesh(Gpu().Renderer(), quad), {})}};
    const CapturedFrame frame = Gpu().Capture(items, {}, ToFrameLighting(spec));

    orc::Surface surface;
    surface.albedo = orc::Albedo({0.8, 0.6, 0.4});
    RequireShaded(frame, 400, 300, ToOracle(spec), surface, {0, 0, -1}, 0.5, 2, "ambient only");
    // Hand-computed: sRGB 0.5 is 0.2140 linear, times 0.5 intensity -> 0.1070 linear; times the
    // linear albedo (0.6038, 0.3185, 0.1329) and re-encoded.
    RequirePixel(frame, 400, 300, {ToRgba(orc::EncodeSrgb(orc::Vec3{0.6038 * 0.1070, 0.3185 * 0.1070, 0.1329 * 0.1070}))}, 2,
        "ambient only, hand-computed");
    RequirePixel(frame, 50, 50, kClearPixel, 0, "outside the quad is untouched");
}

HOLLOW_TEST(Lighting_DiffuseFollowsTheCosineOfTheAngleToTheLight) {
    const SceneSpec spec = HeadOnLight();
    constexpr std::array<double, 7> degrees{0.0, 30.0, 45.0, 60.0, 80.0, 90.0, 120.0};
    std::vector<Quad> quads;
    std::vector<RenderItem> items;
    for (std::size_t i = 0; i < degrees.size(); ++i) {
        const double radians = degrees[i] * kPi / 180.0;
        const UINT x0 = 12 + 112 * static_cast<UINT>(i);
        Quad quad = QuadAtPixels(x0, 200, x0 + 100, 400);
        quad.normal = {static_cast<float>(std::sin(radians)), 0.0f, static_cast<float>(-std::cos(radians))};
        quads.push_back(quad);
        items.push_back(Item(MakeQuadMesh(Gpu().Renderer(), quad), {}));
    }
    const CapturedFrame frame = Gpu().Capture(items, {}, ToFrameLighting(spec));

    const orc::Surface white;
    int previous = 256;
    for (std::size_t i = 0; i < degrees.size(); ++i) {
        const UINT x = 12 + 112 * static_cast<UINT>(i) + 50;
        RequireShaded(frame, x, 300, ToOracle(spec), white, V(quads[i].normal), 0.5, 2,
            "N.L at " + std::to_string(static_cast<int>(degrees[i])) + " degrees");
        const int value = PixelAt(frame, x, 300)[0];
        Require(value <= previous, "brightness never increases as the surface turns away");
        previous = value;
    }
    // Hand-computed anchors: cos 0 = 1 -> white; cos 60 = 0.5 linear -> sRGB 0.7354 -> 188;
    // 90 degrees and beyond receive no light at all (no negative light).
    RequirePixel(frame, 12 + 50, 300, {255, 255, 255, 255}, 1, "facing the light");
    RequirePixel(frame, 12 + 112 * 3 + 50, 300, {188, 188, 188, 255}, 2, "60 degrees");
    RequirePixel(frame, 12 + 112 * 5 + 50, 300, {0, 0, 0, 255}, 1, "grazing (90 degrees)");
    RequirePixel(frame, 12 + 112 * 6 + 50, 300, {0, 0, 0, 255}, 0, "facing away (120 degrees) is not lit");
}

HOLLOW_TEST(Lighting_LightColorAndIntensityScaleTheContribution) {
    // sRGB (1.0, 0.5, 0.25) decodes to (1.0, 0.2140, 0.0509) linear.
    const DirectX::XMFLOAT3 color{1.0f, 0.5f, 0.25f};
    std::vector<RenderItem> items;
    std::vector<float> intensities{0.25f, 0.5f, 1.0f, 2.0f, 0.0f};
    for (std::size_t i = 0; i < intensities.size(); ++i) {
        const UINT x0 = 20 + 150 * static_cast<UINT>(i);
        items.push_back(Item(MakeQuadMesh(Gpu().Renderer(), QuadAtPixels(x0, 200, x0 + 120, 400)), {}));
    }
    // One light per frame (intensity differs), so draw the quads one by one.
    for (std::size_t i = 0; i < intensities.size(); ++i) {
        const SceneSpec spec = HeadOnLight(intensities[i], color);
        const CapturedFrame frame = Gpu().Capture(std::span<const RenderItem>(&items[i], 1), {}, ToFrameLighting(spec));
        const UINT x = 20 + 150 * static_cast<UINT>(i) + 60;
        RequireShaded(frame, x, 300, ToOracle(spec), orc::Surface{}, {0, 0, -1}, 0.5, 2,
            "intensity " + std::to_string(intensities[i]));
    }
    // Hand-computed anchors for intensity 1: red saturates, green is 0.5 sRGB, blue 0.25 sRGB.
    const SceneSpec full = HeadOnLight(1.0f, color);
    const CapturedFrame frame = Gpu().Capture(std::span<const RenderItem>(&items[2], 1), {}, ToFrameLighting(full));
    RequirePixel(frame, 20 + 150 * 2 + 60, 300, {255, 128, 64, 255}, 2, "a colored light tints a white surface");
    // Twice the intensity doubles the linear value and clamps at 1: red stays 255, green 0.428 -> 0.6806.
    const SceneSpec bright = HeadOnLight(2.0f, color);
    const CapturedFrame brightFrame = Gpu().Capture(std::span<const RenderItem>(&items[3], 1), {}, ToFrameLighting(bright));
    RequirePixel(brightFrame, 20 + 150 * 3 + 60, 300, {255, 174, 88, 255}, 2, "intensity above 1 saturates, never wraps");
}

HOLLOW_TEST(Lighting_LightColorMultipliesTheAlbedoPerChannel) {
    // A pure red light on a pure blue surface leaves nothing; on a white surface it shows red.
    SceneSpec red = HeadOnLight(1.0f, {1.0f, 0.0f, 0.0f});
    Quad blue = QuadAtPixels(100, 200, 300, 400);
    blue.color = {0.0f, 0.0f, 1.0f, 1.0f};
    Quad white = QuadAtPixels(400, 200, 600, 400);
    const std::array<RenderItem, 2> items{{Item(MakeQuadMesh(Gpu().Renderer(), blue), {}),
        Item(MakeQuadMesh(Gpu().Renderer(), white), {})}};
    const CapturedFrame frame = Gpu().Capture(items, {}, ToFrameLighting(red));
    RequirePixel(frame, 200, 300, {0, 0, 0, 255}, 1, "red light on a blue surface");
    RequirePixel(frame, 500, 300, {255, 0, 0, 255}, 1, "red light on a white surface");
}

HOLLOW_TEST(Lighting_SeveralLightsAddUpInLinearLight) {
    SceneSpec spec;
    spec.ambientColor = {0.4f, 0.5f, 0.6f};
    spec.ambientIntensity = 0.2f;
    spec.lights.push_back(Light(0.5f, 0.0f, 1.0f, {1.0f, 0.9f, 0.8f}, 0.3f));
    spec.lights.push_back(Light(-0.5f, 0.3f, 1.0f, {0.4f, 0.8f, 1.0f}, 0.25f));
    spec.lights.push_back(Light(0.0f, -0.6f, 1.0f, {1.0f, 0.3f, 0.3f}, 0.2f));
    spec.lights.push_back(Light(0.2f, 0.2f, 1.0f, {0.9f, 0.9f, 0.2f}, 0.15f));

    Quad quad = QuadAtPixels(100, 100, 700, 500);
    quad.color = {0.9f, 0.8f, 0.7f, 1.0f};
    quad.normal = {0.0f, 0.0f, -1.0f};
    const std::array<RenderItem, 1> items{{Item(MakeQuadMesh(Gpu().Renderer(), quad), {})}};
    orc::Surface surface;
    surface.albedo = orc::Albedo({0.9, 0.8, 0.7});

    // Use the first one, two, three and four lights in turn: each added light brightens the pixel
    // exactly as predicted, so the sum is in linear light and every active light counts.
    int previous = -1;
    for (std::size_t count = 1; count <= 4; ++count) {
        SceneSpec subset = spec;
        subset.lights.resize(count);
        const CapturedFrame frame = Gpu().Capture(items, {}, ToFrameLighting(subset));
        RequireShaded(frame, 400, 300, ToOracle(subset), surface, {0, 0, -1}, 0.5, 2,
            std::to_string(count) + " light(s)");
        const int sum = PixelAt(frame, 400, 300)[0] + PixelAt(frame, 400, 300)[1] + PixelAt(frame, 400, 300)[2];
        Require(sum > previous, "every added light adds brightness");
        previous = sum;
    }
}

HOLLOW_TEST(Lighting_OnlyTheDeclaredLightsAreUsed) {
    SceneSpec spec = HeadOnLight(0.5f);
    FrameLighting lighting = ToFrameLighting(spec);
    // Valid but unused entries behind the count must have no effect at all.
    lighting.directionalLights[1] = Light(0.0f, 0.0f, 1.0f, {1.0f, 1.0f, 1.0f}, 5.0f);
    lighting.directionalLights[3] = Light(0.3f, 0.2f, 1.0f, {1.0f, 0.0f, 0.0f}, 5.0f);
    const std::array<RenderItem, 1> items{{Item(MakeQuadMesh(Gpu().Renderer(), QuadAtPixels(100, 100, 700, 500)), {})}};
    const CapturedFrame frame = Gpu().Capture(items, {}, lighting);
    RequireShaded(frame, 400, 300, ToOracle(spec), orc::Surface{}, {0, 0, -1}, 0.5, 2, "one light of intensity 0.5");
}

HOLLOW_TEST(Lighting_ALightBehindTheSurfaceNeitherAddsNorSubtractsLight) {
    // N.L is clamped at zero: a light that shines on the back of the surface leaves the ambient
    // result untouched (an unclamped negative term would darken it). Checked with a light straight
    // behind the quad and one at a grazing angle.
    Quad quad = QuadAtPixels(100, 100, 700, 500);
    quad.color = {0.8f, 0.6f, 0.4f, 1.0f};
    const std::array<RenderItem, 1> items{{Item(MakeQuadMesh(Gpu().Renderer(), quad), {})}};
    orc::Surface surface;
    surface.albedo = orc::Albedo({0.8, 0.6, 0.4});
    for (const auto& [name, travel] : std::array<std::pair<const char*, std::array<float, 3>>, 2>{{
             {"straight behind", {0.0f, 0.0f, -1.0f}}, {"grazing behind", {-0.98f, 0.0f, -0.20f}}}}) {
        SceneSpec spec;
        spec.ambientColor = {0.6f, 0.6f, 0.6f};
        spec.ambientIntensity = 0.5f;
        spec.lights.push_back(Light(travel[0], travel[1], travel[2]));
        const CapturedFrame frame = Gpu().Capture(items, {}, ToFrameLighting(spec));
        RequireShaded(frame, 400, 300, ToOracle(spec), surface, {0, 0, -1}, 0.5, 2, std::string(name) + ": ambient only");
        SceneSpec ambientOnly = spec;
        ambientOnly.lights.clear();
        RequirePixel(frame, 400, 300, PixelAt(Gpu().Capture(items, {}, ToFrameLighting(ambientOnly)), 400, 300), 0,
            std::string(name) + ": identical to the frame without the light");
    }
}

HOLLOW_TEST(Lighting_AlphaIsNotAffectedByLighting) {
    SceneSpec spec = HeadOnLight(0.7f);
    spec.ambientColor = {1.0f, 1.0f, 1.0f};
    spec.ambientIntensity = 0.3f;
    Quad quad = QuadAtPixels(100, 100, 700, 500);
    quad.color = {1.0f, 1.0f, 1.0f, 0.5f};
    const MaterialHandle material = MakeMaterial({}, {1.0f, 1.0f, 1.0f, 0.5f});
    const std::array<RenderItem, 1> items{{Item(MakeQuadMesh(Gpu().Renderer(), quad), material)}};
    const CapturedFrame lit = Gpu().Capture(items, {}, ToFrameLighting(spec));
    const CapturedFrame unlit = Gpu().Capture(items);
    RequireEqual(PixelAt(lit, 400, 300)[3], PixelAt(unlit, 400, 300)[3], "lighting leaves alpha alone");
    RequirePixel(lit, 400, 300, {PixelAt(lit, 400, 300)[0], PixelAt(lit, 400, 300)[1], PixelAt(lit, 400, 300)[2], 64},
        1, "alpha = vertex alpha * material alpha = 0.25");
}

HOLLOW_TEST(Lighting_VertexNormalsNeedNotBeUnitLength) {
    const SceneSpec spec = HeadOnLight(0.8f);
    std::vector<RenderItem> items;
    std::vector<std::array<float, 3>> normals{{0.0f, 0.0f, -5.0f}, {0.0f, 0.0f, -0.001f}, {0.0f, 0.0f, -1.0f}};
    for (std::size_t i = 0; i < normals.size(); ++i) {
        Quad quad = QuadAtPixels(40 + 250 * static_cast<UINT>(i), 200, 240 + 250 * static_cast<UINT>(i), 400);
        quad.normal = normals[i];
        items.push_back(Item(MakeQuadMesh(Gpu().Renderer(), quad), {}));
    }
    const CapturedFrame frame = Gpu().Capture(items, {}, ToFrameLighting(spec));
    for (std::size_t i = 0; i < normals.size(); ++i) {
        RequireShaded(frame, 140 + 250 * static_cast<UINT>(i), 300, ToOracle(spec), orc::Surface{}, {0, 0, -1}, 0.5, 2,
            "normal of length " + std::to_string(normals[i][2]));
    }
}

HOLLOW_TEST(Lighting_NormalsAreInterpolatedAndRenormalizedPerPixel) {
    // Left edge normal tilted -75 degrees, right edge +75 degrees: at the middle the interpolated
    // normal is (0, 0, -0.259), which normalizes to (0, 0, -1) and is lit at full strength. Lighting
    // computed per vertex and blended would instead show 0.259 everywhere.
    const float s = static_cast<float>(std::sin(75.0 * kPi / 180.0));
    const float c = static_cast<float>(std::cos(75.0 * kPi / 180.0));
    const Quad geometry = QuadAtPixels(100, 150, 700, 450);
    const std::array<ColoredVertex, 4> vertices{{
        {{geometry.left, geometry.top, 0.5f}, {1, 1, 1, 1}, {0, 0}, {-s, 0, -c}},
        {{geometry.right, geometry.top, 0.5f}, {1, 1, 1, 1}, {1, 0}, {s, 0, -c}},
        {{geometry.right, geometry.bottom, 0.5f}, {1, 1, 1, 1}, {1, 1}, {s, 0, -c}},
        {{geometry.left, geometry.bottom, 0.5f}, {1, 1, 1, 1}, {0, 1}, {-s, 0, -c}}}};
    const std::array<std::uint32_t, 6> indices{0, 1, 2, 0, 2, 3};
    const std::array<RenderItem, 1> items{{Item(MakeMesh(vertices, indices), {})}};
    const SceneSpec spec = HeadOnLight();
    const CapturedFrame frame = Gpu().Capture(items, {}, ToFrameLighting(spec));

    for (const UINT x : {110u, 200u, 300u, 400u, 500u, 600u, 690u}) {
        const double t = (static_cast<double>(x) + 0.5 - 100.0) / 600.0; // 0 at the left edge, 1 at the right
        const orc::Vec3 normal{(2.0 * t - 1.0) * s, 0.0, -c};
        RequireShaded(frame, x, 300, ToOracle(spec), orc::Surface{}, normal, 0.5, 3,
            "interpolated normal at x=" + std::to_string(x));
    }
    RequirePixel(frame, 400, 300, {255, 255, 255, 255}, 2, "the middle faces the light head-on");
    Require(PixelAt(frame, 110, 300)[0] < 150, "the edges are dark (about 0.27 linear -> sRGB 141)");
}

// ---------------------------------------------------------------------------------------------
// Specular
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(Lighting_SpecularHighlightFollowsBlinnPhong) {
    // Black albedo: the pixel is exactly the highlight. The light is the mirror reflection of the
    // view vector at the world point (0.4, -0.2, 0.5), so the highlight peaks there.
    const orc::Vec3 peak{0.4, -0.2, 0.5};
    const orc::Vec3 travel = MirrorLightTravel(peak);
    SceneSpec spec;
    spec.lights.push_back(Light(static_cast<float>(travel.x), static_cast<float>(travel.y), static_cast<float>(travel.z)));

    Quad quad = FullScreenQuad();
    quad.color = {0.0f, 0.0f, 0.0f, 1.0f};
    const MeshHandle mesh = MakeQuadMesh(Gpu().Renderer(), quad);
    const MaterialHandle glossy = MakeMaterial({0.8f, 64.0f});
    const std::array<RenderItem, 1> items{{Item(mesh, glossy)}};
    const CapturedFrame frame = Gpu().Capture(items, {}, ToFrameLighting(spec));

    orc::Surface surface;
    surface.albedo = {0.0, 0.0, 0.0};
    surface.specularIntensity = 0.8;
    surface.shininess = 64.0;
    // Peak pixel: 0.8 linear -> sRGB 0.906 -> 231 (the pixel center is a fraction of a pixel off).
    const UINT peakX = 560;
    const UINT peakY = 360;
    RequireShaded(frame, peakX, peakY, ToOracle(spec), surface, {0, 0, -1}, 0.5, 3, "highlight peak");
    Require(PixelAt(frame, peakX, peakY)[0] >= 225, "the peak reaches the specular intensity (0.8 linear -> ~231)");
    for (const auto& [x, y] : std::array<std::array<UINT, 2>, 6>{{{560, 330}, {560, 300}, {500, 360}, {480, 360}, {400, 300}, {100, 100}}}) {
        RequireShaded(frame, x, y, ToOracle(spec), surface, {0, 0, -1}, 0.5, 3,
            "highlight at (" + std::to_string(x) + "," + std::to_string(y) + ")");
    }
    // The highlight falls off with the distance from the peak.
    const int atPeak = PixelAt(frame, peakX, peakY)[0];
    const int nearbyValue = PixelAt(frame, 560, 330)[0];
    const int distantValue = PixelAt(frame, 100, 100)[0];
    Require(atPeak > nearbyValue && nearbyValue > distantValue, "peak > nearby > far away");
    // It is white (the light's color), not tinted by the black surface.
    RequireEqual(PixelAt(frame, peakX, peakY)[0], PixelAt(frame, peakX, peakY)[2], "white highlight");
}

HOLLOW_TEST(Lighting_SpecularHighlightTakesTheColorOfTheLightNotTheSurface) {
    const orc::Vec3 peak{0.4, -0.2, 0.5};
    const orc::Vec3 travel = MirrorLightTravel(peak);
    SceneSpec spec;
    spec.lights.push_back(Light(static_cast<float>(travel.x), static_cast<float>(travel.y), static_cast<float>(travel.z),
        {1.0f, 1.0f, 0.5f}, 1.0f));
    Quad quad = FullScreenQuad();
    quad.color = {0.0f, 0.0f, 1.0f, 1.0f}; // a blue surface
    const std::array<RenderItem, 1> items{{Item(MakeQuadMesh(Gpu().Renderer(), quad), MakeMaterial({0.6f, 32.0f}))}};
    const CapturedFrame frame = Gpu().Capture(items, {}, ToFrameLighting(spec));
    orc::Surface surface;
    surface.albedo = orc::Albedo({0.0, 0.0, 1.0});
    surface.specularIntensity = 0.6;
    surface.shininess = 32.0;
    RequireShaded(frame, 560, 360, ToOracle(spec), surface, {0, 0, -1}, 0.5, 3, "yellowish highlight on blue");
    // The diffuse term of a yellow light on a blue surface is nearly black, so what remains is the
    // light-colored highlight: red and green clearly present.
    Require(PixelAt(frame, 560, 360)[0] > 100 && PixelAt(frame, 560, 360)[1] > 100,
        "the highlight is not filtered by the blue albedo");
}

HOLLOW_TEST(Lighting_SpecularNeedsAnIlluminatedSurfaceAndAPositiveIntensity) {
    const orc::Vec3 peak{0.4, -0.2, 0.5};
    const orc::Vec3 travel = MirrorLightTravel(peak);
    SceneSpec spec;
    spec.lights.push_back(Light(static_cast<float>(travel.x), static_cast<float>(travel.y), static_cast<float>(travel.z)));
    Quad matteQuad = FullScreenQuad();
    matteQuad.color = {0.0f, 0.0f, 0.0f, 1.0f};
    {
        // Specular intensity 0 (the default material): no highlight whatever the shininess.
        const std::array<RenderItem, 1> items{{Item(MakeQuadMesh(Gpu().Renderer(), matteQuad), MakeMaterial({0.0f, 64.0f}))}};
        const CapturedFrame frame = Gpu().Capture(items, {}, ToFrameLighting(spec));
        RequirePixel(frame, 560, 360, {0, 0, 0, 255}, 0, "matte material has no highlight");
        const std::array<RenderItem, 1> noMaterial{{Item(MakeQuadMesh(Gpu().Renderer(), matteQuad), {})}};
        RequirePixel(Gpu().Capture(noMaterial, {}, ToFrameLighting(spec)), 560, 360, {0, 0, 0, 255}, 0,
            "an item without a material is matte");
    }
    {
        // The normal faces away from the light: no diffuse and no highlight, even though the half
        // vector computed from the viewer would line up.
        Quad away = matteQuad;
        away.normal = {0.0f, 0.0f, 1.0f};
        const std::array<RenderItem, 1> items{{Item(MakeQuadMesh(Gpu().Renderer(), away), MakeMaterial({1.0f, 64.0f}))}};
        const CapturedFrame frame = Gpu().Capture(items, {}, ToFrameLighting(spec));
        for (const auto& [x, y] : std::array<std::array<UINT, 2>, 3>{{{560, 360}, {400, 300}, {200, 450}}}) {
            RequirePixel(frame, x, y, {0, 0, 0, 255}, 0, "no highlight on the unlit side");
        }
    }
}

HOLLOW_TEST(Lighting_AGrazingLightBehindTheSurfaceProducesNoHighlight) {
    // The Blinn-Phong half vector can line up with the normal even when the light is *behind* the
    // surface (N.L < 0) as long as the light is close to the surface plane and the viewer is in
    // front: with the viewer straight ahead, N.H is 0.63 for the light below. Only the explicit
    // N.L > 0 condition keeps that highlight out. A positive control with the light in front of the
    // surface (same grazing angle) proves that the geometry would otherwise be clearly visible.
    Quad quad = FullScreenQuad();
    quad.color = {0.0f, 0.0f, 0.0f, 1.0f};
    const MeshHandle mesh = MakeQuadMesh(Gpu().Renderer(), quad);
    const MaterialHandle glossy = MakeMaterial({1.0f, 1.0f});
    const std::array<RenderItem, 1> items{{Item(mesh, glossy)}};

    SceneSpec behind; // travels toward the viewer (-X, -Z): it hits the back of the quad
    behind.lights.push_back(Light(-0.98f, 0.0f, -0.20f));
    const CapturedFrame hidden = Gpu().Capture(items, {}, ToFrameLighting(behind));
    for (const auto& [x, y] : std::array<std::array<UINT, 2>, 4>{{{400, 300}, {450, 300}, {300, 350}, {500, 200}}}) {
        RequirePixel(hidden, x, y, {0, 0, 0, 255}, 0,
            "a light behind the surface adds no highlight at (" + std::to_string(x) + "," + std::to_string(y) + ")");
    }

    SceneSpec front; // the same grazing angle, but coming from the viewer's side of the quad
    front.lights.push_back(Light(-0.98f, 0.0f, 0.20f));
    const CapturedFrame shown = Gpu().Capture(items, {}, ToFrameLighting(front));
    orc::Surface surface;
    surface.albedo = {0.0, 0.0, 0.0};
    surface.specularIntensity = 1.0;
    surface.shininess = 1.0;
    RequireShaded(shown, 400, 300, ToOracle(front), surface, {0, 0, -1}, 0.5, 3, "positive control at the center");
    Require(PixelAt(shown, 400, 300)[0] > 150, "the control highlight is clearly visible");
}

HOLLOW_TEST(Lighting_ShininessControlsTheSizeOfTheHighlight) {
    const orc::Vec3 peak{0.0, 0.0, 0.5};
    const orc::Vec3 travel = MirrorLightTravel(peak); // straight along +Z: the highlight peaks at the center
    SceneSpec spec;
    spec.lights.push_back(Light(static_cast<float>(travel.x), static_cast<float>(travel.y), static_cast<float>(travel.z)));
    Quad quad = FullScreenQuad();
    quad.color = {0.0f, 0.0f, 0.0f, 1.0f};
    const MeshHandle mesh = MakeQuadMesh(Gpu().Renderer(), quad);
    std::array<int, 3> atOffset{};
    std::array<int, 3> atCenter{};
    constexpr std::array<float, 3> shininess{4.0f, 32.0f, 512.0f};
    for (std::size_t i = 0; i < shininess.size(); ++i) {
        const std::array<RenderItem, 1> items{{Item(mesh, MakeMaterial({1.0f, shininess[i]}))}};
        const CapturedFrame frame = Gpu().Capture(items, {}, ToFrameLighting(spec));
        orc::Surface surface;
        surface.albedo = {0.0, 0.0, 0.0};
        surface.specularIntensity = 1.0;
        surface.shininess = static_cast<double>(shininess[i]);
        RequireShaded(frame, 400, 300, ToOracle(spec), surface, {0, 0, -1}, 0.5, 3, "center, shininess " + std::to_string(shininess[i]));
        RequireShaded(frame, 560, 300, ToOracle(spec), surface, {0, 0, -1}, 0.5, 3, "off center, shininess " + std::to_string(shininess[i]));
        atCenter[i] = PixelAt(frame, 400, 300)[0];
        atOffset[i] = PixelAt(frame, 560, 300)[0];
    }
    Require(atCenter[0] >= 250 && atCenter[1] >= 250 && atCenter[2] >= 250, "all highlights peak at full strength");
    Require(atOffset[0] > atOffset[1] && atOffset[1] > atOffset[2], "a higher exponent gives a tighter highlight");
}

HOLLOW_TEST(Lighting_SpecularUsesTheCameraPositionOfTheViewMatrix) {
    using namespace DirectX;
    // Camera at c, looking along +Z, identity projection: view space is world space shifted by c,
    // so a quad that fills view space [-1, 1]^2 at depth 0.5 sits at world c + (x, y, 0.5). The
    // camera is placed so that it is not on the line through the origin and the highlight (the
    // view vector would then barely change if the origin were used by mistake).
    const orc::Vec3 camera{-4.0, 3.0, 2.0};
    const orc::Vec3 peakOffset{0.4, -0.2, 0.5};
    const orc::Vec3 travel = MirrorLightTravel(peakOffset);
    SceneSpec spec;
    spec.lights.push_back(Light(static_cast<float>(travel.x), static_cast<float>(travel.y), static_cast<float>(travel.z)));

    Quad quad;
    quad.left = static_cast<float>(camera.x - 1.0);
    quad.right = static_cast<float>(camera.x + 1.0);
    quad.top = static_cast<float>(camera.y + 1.0);
    quad.bottom = static_cast<float>(camera.y - 1.0);
    quad.depth = static_cast<float>(camera.z + 0.5);
    quad.color = {0.0f, 0.0f, 0.0f, 1.0f};
    FrameMatrices frame;
    XMStoreFloat4x4(&frame.view, XMMatrixTranslation(-static_cast<float>(camera.x), -static_cast<float>(camera.y),
        -static_cast<float>(camera.z)));
    const std::array<RenderItem, 1> items{{Item(MakeQuadMesh(Gpu().Renderer(), quad), MakeMaterial({0.8f, 64.0f}))}};
    const CapturedFrame captured = Gpu().Capture(items, frame, ToFrameLighting(spec));

    orc::Surface surface;
    surface.albedo = {0.0, 0.0, 0.0};
    surface.specularIntensity = 0.8;
    surface.shininess = 64.0;
    const orc::Scene scene = ToOracle(spec, camera);
    for (const auto& [x, y] : std::array<std::array<UINT, 2>, 4>{{{560, 360}, {560, 330}, {500, 360}, {100, 100}}}) {
        const orc::Vec3 world = WorldAtPixel(x, y, 0.5) + camera;
        const Rgba expected = ToRgba(orc::Shade(scene, surface, world, {0, 0, -1}));
        RequirePixel(captured, x, y, expected, 3, "highlight with the camera away from the origin, pixel ("
            + std::to_string(x) + "," + std::to_string(y) + ")");
    }
    Require(PixelAt(captured, 560, 360)[0] >= 225, "the highlight peak is where the view vector says");

    // A renderer that assumed the camera at the world origin would see a very different picture:
    // prove that this test is sensitive to the camera position.
    const orc::Vec3 wrongCamera{};
    const orc::Vec3 world = WorldAtPixel(560, 360, 0.5) + camera;
    const Rgba wrong = ToRgba(orc::Shade(ToOracle(spec, wrongCamera), surface, world, {0, 0, -1}));
    Require(std::abs(wrong[0] - PixelAt(captured, 560, 360)[0]) > 100, "a camera at the origin would give another picture");
}

// ---------------------------------------------------------------------------------------------
// Normal matrix: world transforms and non-uniform scale
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(Lighting_SpecularUsesTheWorldPositionOfTheSurfacePoint) {
    using namespace DirectX;
    // The quad is authored around the origin and moved by its world matrix. The view vector must
    // come from the *world* position of each pixel: the highlight peaks where the half vector
    // equals the normal there. Taking the object-space position instead would put the peak
    // 0.4 / -0.2 units away from where it belongs.
    const orc::Vec3 peak{0.5, -0.15, 0.5};
    const orc::Vec3 travel = MirrorLightTravel(peak);
    SceneSpec spec;
    spec.lights.push_back(Light(static_cast<float>(travel.x), static_cast<float>(travel.y), static_cast<float>(travel.z)));

    Quad quad;
    quad.left = -0.5f;
    quad.right = 0.5f;
    quad.top = 0.5f;
    quad.bottom = -0.5f;
    quad.depth = 0.5f;
    quad.color = {0.0f, 0.0f, 0.0f, 1.0f};
    const std::array<RenderItem, 1> items{{Item(MakeQuadMesh(Gpu().Renderer(), quad), MakeMaterial({0.9f, 48.0f}),
        XMMatrixTranslation(0.4f, -0.2f, 0.0f))}};
    const CapturedFrame frame = Gpu().Capture(items, {}, ToFrameLighting(spec));

    orc::Surface surface;
    surface.albedo = {0.0, 0.0, 0.0};
    surface.specularIntensity = 0.9;
    surface.shininess = 48.0;
    for (const auto& [x, y] : std::array<std::array<UINT, 2>, 6>{{{600, 345}, {560, 345}, {600, 300}, {640, 380}, {450, 250}, {700, 450}}}) {
        RequireShaded(frame, x, y, ToOracle(spec), surface, {0, 0, -1}, 0.5, 3,
            "highlight of the translated quad at (" + std::to_string(x) + "," + std::to_string(y) + ")");
    }
    Require(PixelAt(frame, 600, 345)[0] >= 200, "the peak of the translated quad is bright");
    Require(PixelAt(frame, 600, 345)[0] > PixelAt(frame, 450, 250)[0] + 100, "and clearly brighter than its surroundings");
}

HOLLOW_TEST(Lighting_TheFlatNormalFallbackIsComputedInWorldSpace) {
    using namespace DirectX;
    // NaN vertex normals select the geometric normal of the triangle. The quad is turned by its
    // world matrix, so that normal has to be the *world-space* one: a light along +X lights it by
    // sin(angle); deriving the normal from object-space positions would keep (0, 0, -1), which
    // this light never touches.
    const float angle = 0.6f;
    SceneSpec spec;
    spec.lights.push_back(Light(-1.0f, 0.0f, 0.0f));
    Quad quad = QuadAtPixels(0, 0, 800, 600);
    quad.left = -0.5f;
    quad.right = 0.5f;
    quad.top = 0.5f;
    quad.bottom = -0.5f;
    quad.depth = 0.5f;
    quad.color = {1.0f, 1.0f, 1.0f, 1.0f};
    quad.normal = {kNaN, kNaN, kNaN};
    const XMMATRIX world = XMMatrixRotationY(-angle); // row vectors: this turns (0, 0, -1) toward +X
    const std::array<RenderItem, 1> items{{Item(MakeQuadMesh(Gpu().Renderer(), quad), {}, world)}};
    const CapturedFrame frame = Gpu().Capture(items, {}, ToFrameLighting(spec));

    const orc::Vec3 worldNormal = ReferenceWorldNormal(world, {0.0, 0.0, -1.0});
    Require(worldNormal.x > 0.5 && worldNormal.x < 0.6, "the turned normal leans toward +X");
    orc::Surface surface;
    surface.albedo = {1.0, 1.0, 1.0};
    for (const auto& [x, y] : std::array<std::array<UINT, 2>, 3>{{{300, 300}, {200, 200}, {380, 400}}}) {
        RequireShaded(frame, x, y, ToOracle(spec), surface, worldNormal, 0.5, 2,
            "flat normal of the turned quad at (" + std::to_string(x) + "," + std::to_string(y) + ")");
    }
    Require(PixelAt(frame, 300, 300)[0] > 150, "the turned quad is lit (the object-space normal would leave it black)");
}

HOLLOW_TEST(Lighting_NormalsFollowNonUniformScaleViaTheInverseTranspose) {
    using namespace DirectX;
    const SceneSpec spec = HeadOnLight();
    const float h = static_cast<float>(std::sqrt(0.5));
    // A 45-degree normal on a quad squashed to a quarter of its height: the right normal tilts
    // toward the squashed axis (N.L = 0.2425), the wrong one (the world matrix itself) away
    // from it (N.L = 0.9701).
    Quad quad = QuadAtPixels(0, 0, 800, 600); // full screen in object space, shrunk by the world matrix
    quad.left = -0.5f;
    quad.right = 0.5f;
    quad.top = 1.0f;
    quad.bottom = -1.0f;
    quad.normal = {0.0f, h, -h};
    const MeshHandle mesh = MakeQuadMesh(Gpu().Renderer(), quad);

    struct Case {
        const char* name;
        XMMATRIX world;
    };
    const std::array<Case, 4> cases{{
        {"y squashed to 1/4", XMMatrixScaling(1.0f, 0.25f, 1.0f) * XMMatrixTranslation(-0.5f, 0.0f, 0.0f)},
        {"x stretched 2x, y squashed", XMMatrixScaling(0.5f, 0.15f, 1.0f) * XMMatrixTranslation(0.4f, 0.4f, 0.0f)},
        {"uniform scale 0.4", XMMatrixScaling(0.4f, 0.4f, 1.0f) * XMMatrixTranslation(0.5f, -0.5f, 0.0f)},
        {"scaled then rotated about z", XMMatrixScaling(1.0f, 0.2f, 1.0f) * XMMatrixRotationZ(0.5f)
            * XMMatrixTranslation(-0.45f, -0.5f, 0.0f)}}};

    for (const Case& test : cases) {
        const std::array<RenderItem, 1> items{{Item(mesh, {}, test.world)}};
        const CapturedFrame frame = Gpu().Capture(items, {}, ToFrameLighting(spec));
        const orc::Vec3 normal = ReferenceWorldNormal(test.world, V(quad.normal));
        // Probe the middle of the transformed quad.
        const orc::Vec3 center = TransformPoint(test.world, {0.0, 0.0, 0.5});
        const auto x = static_cast<UINT>((center.x + 1.0) * 0.5 * kTargetWidth);
        const auto y = static_cast<UINT>((1.0 - center.y) * 0.5 * kTargetHeight);
        RequireShaded(frame, x, y, ToOracle(spec), orc::Surface{}, normal, 0.5, 2, test.name);
    }
    // The first case, spelled out: normal (0, 2.83, -0.71) -> unit (0, 0.970, -0.243) -> N.L 0.2425
    // -> linear 0.2425 -> sRGB 0.5296 -> 135.
    const std::array<RenderItem, 1> first{{Item(mesh, {}, cases[0].world)}};
    const CapturedFrame frame = Gpu().Capture(first, {}, ToFrameLighting(spec));
    RequirePixel(frame, 200, 300, {135, 135, 135, 255}, 2, "squashed quad, hand-computed");
}

HOLLOW_TEST(Lighting_WorldRotationRotatesTheNormals) {
    using namespace DirectX;
    SceneSpec spec;
    spec.lights.push_back(Light(-0.7f, -0.2f, 0.6f));
    // The square quad maps onto itself under a quarter turn, but its normal does not.
    Quad quad = QuadAtPixels(200, 100, 600, 500);
    quad.left = -0.5f;
    quad.right = 0.5f;
    quad.top = 0.5f;
    quad.bottom = -0.5f;
    quad.normal = {0.8f, 0.0f, -0.6f};
    const MeshHandle mesh = MakeQuadMesh(Gpu().Renderer(), quad);
    for (const float angle : {0.0f, 1.5707964f, 3.1415927f, -1.5707964f, 0.6f}) {
        const XMMATRIX world = XMMatrixRotationZ(angle);
        const std::array<RenderItem, 1> items{{Item(mesh, {}, world)}};
        const CapturedFrame frame = Gpu().Capture(items, {}, ToFrameLighting(spec));
        const orc::Vec3 normal = ReferenceWorldNormal(world, V(quad.normal));
        RequireShaded(frame, 400, 300, ToOracle(spec), orc::Surface{}, normal, 0.5, 2,
            "rotated by " + std::to_string(angle) + " rad");
    }
}

// ---------------------------------------------------------------------------------------------
// Missing and broken normals
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(Lighting_ZeroAndNonFiniteNormalsFallBackToTheGeometricNormal) {
    // The light travels (0.5, 0, 0.866), so a surface facing the viewer, (0, 0, -1), receives
    // N.L = 0.866 (-> sRGB 0.942 -> 240). A shader that used a NaN or zero normal would draw black.
    SceneSpec spec;
    spec.lights.push_back(Light(0.5f, 0.0f, 0.8660254f));
    struct Case {
        const char* name;
        std::array<float, 3> normal;
    };
    const std::array<Case, 6> cases{{
        {"NaN", {kNaN, kNaN, kNaN}},
        {"zero", {0.0f, 0.0f, 0.0f}},
        {"infinite", {kInf, 0.0f, 0.0f}},
        {"partly NaN", {0.0f, kNaN, -1.0f}},
        {"overflowing", {1e30f, 1e30f, 1e30f}},
        {"vanishing", {1e-30f, 0.0f, 0.0f}}}};
    std::vector<RenderItem> items;
    for (std::size_t i = 0; i < cases.size(); ++i) {
        Quad quad = QuadAtPixels(10 + 130 * static_cast<UINT>(i), 200, 120 + 130 * static_cast<UINT>(i), 400);
        quad.normal = cases[i].normal;
        items.push_back(Item(MakeQuadMesh(Gpu().Renderer(), quad), {}));
    }
    const CapturedFrame frame = Gpu().Capture(items, {}, ToFrameLighting(spec));
    for (std::size_t i = 0; i < cases.size(); ++i) {
        const UINT x = 10 + 130 * static_cast<UINT>(i) + 55;
        RequireShaded(frame, x, 300, ToOracle(spec), orc::Surface{}, {0, 0, -1}, 0.5, 2,
            std::string(cases[i].name) + " normal is replaced by the flat normal");
        RequirePixel(frame, x, 300, {240, 240, 240, 255}, 2, std::string(cases[i].name) + " normal, hand-computed");
    }
}

HOLLOW_TEST(Lighting_OnlyTheTrianglesWithBrokenNormalsUseTheFlatNormal) {
    SceneSpec spec;
    spec.lights.push_back(Light(0.5f, 0.0f, 0.8660254f));
    // Triangle 1 (top-left, top-right, bottom-right) has valid tilted normals; triangle 2 (top-left,
    // bottom-right, bottom-left) includes the vertex with a NaN normal.
    const Quad geometry = QuadAtPixels(100, 100, 700, 500);
    const float h = static_cast<float>(std::sqrt(0.5));
    const std::array<float, 3> tilted{h, 0.0f, -h};
    const std::array<ColoredVertex, 4> vertices{{
        {{geometry.left, geometry.top, 0.5f}, {1, 1, 1, 1}, {0, 0}, tilted},
        {{geometry.right, geometry.top, 0.5f}, {1, 1, 1, 1}, {1, 0}, tilted},
        {{geometry.right, geometry.bottom, 0.5f}, {1, 1, 1, 1}, {1, 1}, tilted},
        {{geometry.left, geometry.bottom, 0.5f}, {1, 1, 1, 1}, {0, 1}, {kNaN, kNaN, kNaN}}}};
    const std::array<std::uint32_t, 6> indices{0, 1, 2, 0, 2, 3};
    const std::array<RenderItem, 1> items{{Item(MakeMesh(vertices, indices), {})}};
    const CapturedFrame frame = Gpu().Capture(items, {}, ToFrameLighting(spec));
    // Upper right (inside triangle 1) is shaded with the tilted vertex normal: N.L = -0.354 + 0.612.
    RequireShaded(frame, 600, 180, ToOracle(spec), orc::Surface{}, V(tilted), 0.5, 2, "triangle with valid normals");
    // Lower left (inside triangle 2) falls back to the flat normal (0, 0, -1).
    RequireShaded(frame, 200, 420, ToOracle(spec), orc::Surface{}, {0, 0, -1}, 0.5, 2, "triangle with a NaN vertex normal");
    Require(PixelAt(frame, 600, 180)[0] != PixelAt(frame, 200, 420)[0], "the two triangles are shaded differently");
}

HOLLOW_TEST(Lighting_FlatNormalFallbackFacesTheViewerUnderPerspective) {
    using namespace DirectX;
    // The ground quad with every normal destroyed, seen at an angle from above, with a sun right
    // above it. The geometric normal must come out as +Y (toward the camera side of the surface):
    // had the derivative cross product the wrong sign the ground would be unlit.
    std::array<ColoredVertex, 4> vertices = game::GroundVertices;
    for (ColoredVertex& vertex : vertices) {
        vertex.normal = {kNaN, kNaN, kNaN};
        vertex.color = {1.0f, 1.0f, 1.0f, 1.0f};
    }
    const MeshHandle ground = MakeMesh(vertices, game::GroundIndices);
    FrameMatrices frame;
    const XMVECTOR eye = XMVectorSet(0.0f, 2.0f, -4.0f, 1.0f);
    XMStoreFloat4x4(&frame.view, XMMatrixLookAtLH(eye, XMVectorSet(0.0f, 0.0f, 2.0f, 1.0f), XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f)));
    XMStoreFloat4x4(&frame.projection, XMMatrixPerspectiveFovLH(XM_PI / 3.0f,
        static_cast<float>(kTargetWidth) / static_cast<float>(kTargetHeight), 0.1f, 100.0f));
    SceneSpec spec;
    spec.lights.push_back(Light(0.3f, -1.0f, 0.2f));

    const std::array<RenderItem, 1> items{{Item(ground, {})}};
    const CapturedFrame captured = Gpu().Capture(items, frame, ToFrameLighting(spec));
    const orc::Scene scene = ToOracle(spec, {0.0, 2.0, -4.0});
    for (const orc::Vec3& point : {orc::Vec3{0.0, 0.0, 0.0}, orc::Vec3{3.0, 0.0, 3.0}, orc::Vec3{-4.0, 0.0, 6.0},
             orc::Vec3{1.0, 0.0, -1.0}, orc::Vec3{-2.0, 0.0, 12.0}}) {
        const ProjectedPixel pixel = ProjectToPixel(frame, point);
        const Rgba expected = ToRgba(orc::Shade(scene, orc::Surface{}, point, {0, 1, 0}));
        RequirePixel(captured, pixel.x, pixel.y, expected, 2, "flat-shaded ground at z=" + std::to_string(point.z));
        Require(PixelAt(captured, pixel.x, pixel.y)[0] > 150, "the ground is clearly lit, not black");
    }
}

// ---------------------------------------------------------------------------------------------
// State handling
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(Lighting_EachItemUsesItsOwnMaterialConstants) {
    const orc::Vec3 peak{0.4, -0.2, 0.5};
    const orc::Vec3 travel = MirrorLightTravel(peak);
    SceneSpec spec;
    spec.ambientColor = {1.0f, 1.0f, 1.0f};
    spec.ambientIntensity = 0.1f;
    spec.lights.push_back(Light(static_cast<float>(travel.x), static_cast<float>(travel.y), static_cast<float>(travel.z), {1, 1, 1}, 0.5f));

    // Four side-by-side strips, each wide enough to include the mirror point? No: the strips share
    // the highlight only at x ~ 560, so give every item a full-screen quad drawn at its own depth
    // and compare the front-most one per frame instead. Here: draw them in separate frames in an
    // order that would expose a stale constant buffer, plus once together with the matte one last.
    const std::array<SpecularParams, 4> parameters{{{0.9f, 16.0f}, {0.0f, 32.0f}, {0.3f, 256.0f}, {0.6f, 4.0f}}};
    const std::array<DirectX::XMFLOAT4, 4> bases{{{1.0f, 1.0f, 1.0f, 1.0f}, {0.6f, 0.8f, 1.0f, 1.0f}, {1.0f, 0.5f, 0.5f, 1.0f}, {0.9f, 0.9f, 0.9f, 1.0f}}};
    std::vector<RenderItem> items;
    for (std::size_t i = 0; i < parameters.size(); ++i) {
        Quad quad = FullScreenQuad(0.9f - 0.1f * static_cast<float>(i)); // later items are nearer
        quad.left = -1.0f + 0.5f * static_cast<float>(i);
        quad.right = quad.left + 0.5f;
        quad.color = {0.7f, 0.7f, 0.7f, 1.0f};
        items.push_back(Item(MakeQuadMesh(Gpu().Renderer(), quad), MakeMaterial(parameters[i], bases[i])));
    }
    const CapturedFrame frame = Gpu().Capture(items, {}, ToFrameLighting(spec));
    for (std::size_t i = 0; i < parameters.size(); ++i) {
        const UINT x = 100 + 200 * static_cast<UINT>(i);
        const UINT y = 300;
        orc::Surface surface;
        surface.albedo = orc::Albedo({0.7, 0.7, 0.7}, {bases[i].x, bases[i].y, bases[i].z});
        surface.specularIntensity = parameters[i].intensity;
        surface.shininess = parameters[i].shininess;
        RequireShaded(frame, x, y, ToOracle(spec), surface, {0, 0, -1}, 0.9 - 0.1 * static_cast<double>(i), 3,
            "item " + std::to_string(i) + " with its own specular parameters and base color");
    }
    // Drawing a plain item after materials with strong highlights must not inherit any of them.
    std::vector<RenderItem> mixed = items;
    Quad plainQuad = FullScreenQuad(0.2f);
    plainQuad.left = -1.0f;
    plainQuad.right = -0.5f;
    plainQuad.color = {0.7f, 0.7f, 0.7f, 1.0f};
    mixed.push_back(Item(MakeQuadMesh(Gpu().Renderer(), plainQuad), {}));
    const CapturedFrame again = Gpu().Capture(mixed, {}, ToFrameLighting(spec));
    orc::Surface plain;
    plain.albedo = orc::Albedo({0.7, 0.7, 0.7});
    RequireShaded(again, 100, 300, ToOracle(spec), plain, {0, 0, -1}, 0.2, 3, "a material-less item is matte white");
}

HOLLOW_TEST(Lighting_FrameLightingDoesNotLeakBetweenFrames) {
    Quad quad = QuadAtPixels(100, 100, 700, 500);
    quad.color = {0.9f, 0.8f, 0.7f, 1.0f};
    const std::array<RenderItem, 1> items{{Item(MakeQuadMesh(Gpu().Renderer(), quad), MakeMaterial({0.4f, 24.0f}))}};
    orc::Surface surface;
    surface.albedo = orc::Albedo({0.9, 0.8, 0.7});
    surface.specularIntensity = 0.4;
    surface.shininess = 24.0;

    SceneSpec four;
    four.ambientColor = {0.5f, 0.6f, 0.9f};
    four.ambientIntensity = 0.3f;
    four.lights = {Light(0.5f, 0.0f, 1.0f, {1.0f, 0.9f, 0.8f}, 0.4f), Light(-0.5f, 0.3f, 1.0f, {0.4f, 0.8f, 1.0f}, 0.3f),
        Light(0.0f, -0.6f, 1.0f, {1.0f, 0.3f, 0.3f}, 0.2f), Light(0.2f, 0.2f, 1.0f, {0.9f, 0.9f, 0.2f}, 0.15f)};
    const SceneSpec one = HeadOnLight(0.6f);
    const SceneSpec unlit;

    // Four lights, one light, unlit (default), four lights again, unlit again: every frame must be
    // exactly what its own lighting predicts, regardless of what came before.
    const std::array<const SceneSpec*, 5> sequence{&four, &one, &unlit, &four, &unlit};
    for (std::size_t frameIndex = 0; frameIndex < sequence.size(); ++frameIndex) {
        const SceneSpec& spec = *sequence[frameIndex];
        const bool isUnlit = &spec == &unlit;
        const CapturedFrame frame = isUnlit ? Gpu().Capture(items) : Gpu().Capture(items, {}, ToFrameLighting(spec));
        orc::Scene scene = ToOracle(spec);
        if (isUnlit) {
            scene.ambientColor = {1.0, 1.0, 1.0};
            scene.ambientIntensity = 1.0;
        }
        RequireShaded(frame, 400, 300, scene, surface, {0, 0, -1}, 0.5, 3, "frame " + std::to_string(frameIndex));
        RequireShaded(frame, 150, 450, scene, surface, {0, 0, -1}, 0.5, 3, "frame " + std::to_string(frameIndex) + ", corner");
    }
}

HOLLOW_TEST(Lighting_InvalidLightingAndMatricesAreRejectedBeforeAnyDrawing) {
    D3D11Renderer& renderer = Gpu().Renderer();
    const std::array<RenderItem, 1> items{{Item(MakeQuadMesh(renderer, QuadAtPixels(100, 100, 700, 500)), {})}};
    const SceneSpec reference = HeadOnLight(0.6f);
    const CapturedFrame before = Gpu().Capture(items, {}, ToFrameLighting(reference));

    const auto rejects = [&](const FrameMatrices& frame, const FrameLighting& lighting, const char* what) {
        RequireThrows<std::invalid_argument>([&] { (void)Gpu().Capture(items, frame, lighting); }, what);
        RequireThrows<std::invalid_argument>([&] { (void)renderer.RenderFrame(kClearColor, items, frame, lighting); },
            std::string(what) + " (RenderFrame)");
    };
    const auto lightingWith = [](auto&& mutate) {
        FrameLighting lighting = ToFrameLighting(HeadOnLight());
        mutate(lighting);
        return lighting;
    };
    rejects({}, lightingWith([](FrameLighting& l) { l.directionalLights[0].direction = {0, 0, 0}; }), "zero light direction");
    rejects({}, lightingWith([](FrameLighting& l) { l.directionalLights[0].direction = {kNaN, 0, 1}; }), "NaN light direction");
    rejects({}, lightingWith([](FrameLighting& l) { l.directionalLights[0].intensity = -1.0f; }), "negative intensity");
    rejects({}, lightingWith([](FrameLighting& l) { l.directionalLights[0].intensity = kInf; }), "infinite intensity");
    rejects({}, lightingWith([](FrameLighting& l) { l.directionalLights[0].color = {1, kNaN, 1}; }), "NaN light color");
    rejects({}, lightingWith([](FrameLighting& l) { l.directionalLightCount = 5; }), "five lights");
    rejects({}, lightingWith([](FrameLighting& l) { l.ambientIntensity = kNaN; }), "NaN ambient intensity");
    rejects({}, lightingWith([](FrameLighting& l) { l.ambientColor = {-1, 0, 0}; }), "negative ambient color");

    FrameMatrices nanView;
    nanView.view.m[1][1] = kNaN;
    rejects(nanView, FrameLighting{}, "NaN view matrix");
    FrameMatrices singularView;
    singularView.view = DirectX::XMFLOAT4X4{};
    rejects(singularView, FrameLighting{}, "all-zero (non-invertible) view matrix");
    FrameMatrices infProjection;
    infProjection.projection.m[2][2] = kInf;
    rejects(infProjection, FrameLighting{}, "infinite projection matrix");

    // Nothing was changed by the rejected frames: the same valid frame renders identically.
    const CapturedFrame after = Gpu().Capture(items, {}, ToFrameLighting(reference));
    Require(before.rgba == after.rgba, "a rejected frame leaves no trace");
}

HOLLOW_TEST(Material_SpecularParametersAreValidatedAndReadBack) {
    D3D11Renderer& renderer = Gpu().Renderer();
    const MaterialHandle material = renderer.CreateMaterial({1, 1, 1, 1}, {}, {}, SpecularParams{0.25f, 48.0f});
    RequireEqual(material->Specular().intensity, 0.25f, "specular intensity");
    RequireEqual(material->Specular().shininess, 48.0f, "shininess");
    const MaterialHandle matte = renderer.CreateMaterial();
    RequireEqual(matte->Specular().intensity, 0.0f, "materials are matte by default");

    const auto rejects = [&](SpecularParams specular, const char* what) {
        RequireThrows<std::invalid_argument>([&] { (void)renderer.CreateMaterial({1, 1, 1, 1}, {}, {}, specular); }, what);
    };
    rejects({-0.5f, 32.0f}, "negative specular intensity");
    rejects({kNaN, 32.0f}, "NaN specular intensity");
    rejects({kInf, 32.0f}, "infinite specular intensity");
    rejects({1000.0f, 32.0f}, "huge specular intensity");
    rejects({0.5f, 0.0f}, "zero shininess");
    rejects({0.5f, -2.0f}, "negative shininess");
    rejects({0.5f, kNaN}, "NaN shininess");
    rejects({0.5f, 1e6f}, "huge shininess");
    // The limits themselves are valid.
    (void)renderer.CreateMaterial({1, 1, 1, 1}, {}, {}, SpecularParams{kMaxSpecularIntensity, kMaxShininess});
    (void)renderer.CreateMaterial({1, 1, 1, 1}, {}, {}, SpecularParams{0.0f, kMinShininess});
}

// ---------------------------------------------------------------------------------------------
// The production geometry, lit end to end
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(ProductionScene_LitCubesAndGroundMatchTheReferenceAtEveryProbe) {
    using namespace DirectX;
    D3D11Renderer& renderer = Gpu().Renderer();

    // The camera orbits above and to the right of the scene, so that three to four faces of each
    // cube catch different mixes of sun, fill light and highlight. (Probe points below were chosen
    // to be inside the view and not hidden behind another cube.)
    FrameMatrices frame;
    const XMVECTOR eye = XMVectorSet(4.0f, 4.5f, -4.0f, 1.0f);
    XMStoreFloat4x4(&frame.view, XMMatrixLookAtLH(eye, XMVectorSet(0.0f, 0.8f, 3.5f, 1.0f), XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f)));
    XMStoreFloat4x4(&frame.projection, XMMatrixPerspectiveFovLH(XM_PI / 3.0f,
        static_cast<float>(kTargetWidth) / static_cast<float>(kTargetHeight), 0.1f, 100.0f));
    const orc::Vec3 camera{4.0, 4.5, -4.0};

    // The demo's lighting.
    SceneSpec spec;
    spec.ambientColor = {0.62f, 0.70f, 0.85f};
    spec.ambientIntensity = 0.30f;
    spec.lights.push_back(Light(0.45f, -0.80f, 0.40f, {1.00f, 0.95f, 0.85f}, 1.00f));
    spec.lights.push_back(Light(-0.60f, -0.30f, -0.70f, {0.55f, 0.65f, 0.85f}, 0.30f));
    const orc::Scene scene = ToOracle(spec, camera);

    const MeshHandle cubeMesh = renderer.CreateMesh(renderer.CreateVertexBuffer(game::CubeVertices),
        renderer.CreateIndexBuffer(game::CubeIndices));
    const MeshHandle groundMesh = renderer.CreateMesh(renderer.CreateVertexBuffer(game::GroundVertices),
        renderer.CreateIndexBuffer(game::GroundIndices));
    const SpecularParams groundSpecular{0.06f, 12.0f};
    const SpecularParams polished{0.7f, 64.0f};
    const SpecularParams dull{0.12f, 8.0f};
    const DirectX::XMFLOAT4 groundBase{0.85f, 0.95f, 0.85f, 1.0f};

    struct Cube {
        XMMATRIX world;
        SpecularParams specular;
    };
    const std::array<Cube, 3> cubes{{
        {XMMatrixTranslation(0.0f, 0.75f, 0.0f), polished},
        {XMMatrixRotationY(0.9f) * XMMatrixTranslation(-3.0f, 0.75f, 3.0f), dull},
        {XMMatrixScaling(0.75f, 1.5f, 0.75f) * XMMatrixRotationY(-0.5f) * XMMatrixTranslation(3.0f, 1.125f, 5.0f), dull}}};

    std::vector<RenderItem> items;
    items.push_back(Item(groundMesh, renderer.CreateMaterial(groundBase, {}, {}, groundSpecular)));
    for (const Cube& cube : cubes) {
        items.push_back(Item(cubeMesh, renderer.CreateMaterial({1, 1, 1, 1}, {}, {}, cube.specular), cube.world));
    }
    const CapturedFrame captured = Gpu().Capture(items, frame, ToFrameLighting(spec));

    // Ground probes (away from the cubes).
    orc::Surface groundSurface;
    groundSurface.albedo = orc::Albedo({1, 1, 1}, {groundBase.x, groundBase.y, groundBase.z});
    groundSurface.specularIntensity = groundSpecular.intensity;
    groundSurface.shininess = groundSpecular.shininess;
    for (const orc::Vec3& point : {orc::Vec3{4.5, 0.0, 0.5}, orc::Vec3{0.0, 0.0, 8.0}, orc::Vec3{1.5, 0.0, 6.0},
             orc::Vec3{-1.0, 0.0, -1.0}, orc::Vec3{2.0, 0.0, 2.0}, orc::Vec3{5.0, 0.0, 2.0}}) {
        const ProjectedPixel pixel = ProjectToPixel(frame, point);
        RequirePixel(captured, pixel.x, pixel.y, ToRgba(orc::Shade(scene, groundSurface, point, {0, 1, 0})), 4,
            "ground at (" + std::to_string(point.x) + ", " + std::to_string(point.z) + ")");
    }

    // Every visible face of every cube, probed at its center.
    struct Face {
        orc::Vec3 normal;
        std::size_t firstVertex;
    };
    const std::array<Face, 6> faces{{{{0, 0, -1}, 0}, {{0, 0, 1}, 4}, {{-1, 0, 0}, 8}, {{1, 0, 0}, 12}, {{0, 1, 0}, 16}, {{0, -1, 0}, 20}}};
    int probes = 0;
    for (std::size_t cubeIndex = 0; cubeIndex < cubes.size(); ++cubeIndex) {
        const Cube& cube = cubes[cubeIndex];
        for (const Face& face : faces) {
            const orc::Vec3 centerLocal = face.normal * 0.75;
            const orc::Vec3 centerWorld = TransformPoint(cube.world, centerLocal);
            const orc::Vec3 normalWorld = orc::Normalize(ReferenceWorldNormal(cube.world, face.normal));
            if (orc::Dot(normalWorld, orc::Normalize(camera - centerWorld)) < 0.2) {
                continue; // facing away or at a grazing angle
            }
            const auto& corner = game::CubeVertices[face.firstVertex];
            orc::Surface surface;
            surface.albedo = orc::Albedo({corner.color[0], corner.color[1], corner.color[2]});
            surface.specularIntensity = cube.specular.intensity;
            surface.shininess = cube.specular.shininess;
            const ProjectedPixel pixel = ProjectToPixel(frame, centerWorld);
            RequirePixel(captured, pixel.x, pixel.y, ToRgba(orc::Shade(scene, surface, centerWorld, normalWorld)), 4,
                "cube " + std::to_string(cubeIndex) + " face with normal (" + std::to_string(face.normal.x) + ", "
                + std::to_string(face.normal.y) + ", " + std::to_string(face.normal.z) + ")");
            ++probes;
        }
    }
    Require(probes >= 8, "two to three faces of each cube were probed (" + std::to_string(probes) + ")");
}

int main(int argc, char* argv[]) {
    return RunGpuSuite("HollowLightingRenderTests", argc, argv);
}
