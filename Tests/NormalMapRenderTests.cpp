// Exercises the production shader and renderer, against an independent analytic lighting oracle.
// All normal texels are uploaded as LINEAR data: decoding these as sRGB changes the predicted
// diffuse term substantially and is caught by the oracle probes.
#include "GpuTestSupport.h"
#include "LightingOracle.h"

#include <SDL3/SDL_main.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace hollow;
using namespace hollow::test;
namespace orc = hollow::test::oracle;

namespace {

constexpr DirectX::XMFLOAT4 kBase{0.62f, 0.48f, 0.33f, 1.0f};
constexpr TextureSampling kPointClamp{TextureFilter::Point, TextureAddress::Clamp};
constexpr std::array<std::uint8_t, 4> kTilt{204, 153, 230, 255};

TextureHandle NormalTexture(D3D11Renderer& renderer, std::array<std::uint8_t, 4> rgba) {
    ImageData image;
    image.width = image.height = 1;
    image.pixels.assign(rgba.begin(), rgba.end());
    return renderer.CreateTexture(image, TextureOptions{ColorSpace::Linear, false});
}

MaterialHandle Mapped(const TextureHandle& normal, float strength = 1.0f,
        SpecularParams specular = {}) {
    return Gpu().Renderer().CreateMaterial(kBase, {}, kPointClamp, specular, normal, strength);
}

RenderItem Item(const MeshHandle& mesh, MaterialHandle material = {}) {
    RenderItem item;
    item.mesh = mesh;
    item.material = std::move(material);
    return item;
}

Quad ScreenQuad() {
    Quad quad;
    quad.left = -1.0f; quad.right = 1.0f;
    quad.top = 1.0f; quad.bottom = -1.0f;
    return quad;
}

CapturedFrame Capture(const MeshHandle& mesh, const MaterialHandle& material,
        const FrameLighting& lighting) {
    const std::array<RenderItem, 1> items{{Item(mesh, material)}};
    return Gpu().Capture(items, {}, lighting);
}

FrameLighting ObliqueLight() {
    FrameLighting lighting;
    lighting.ambientColor = {0.25f, 0.28f, 0.32f};
    lighting.ambientIntensity = 0.2f;
    lighting.directionalLightCount = 1;
    lighting.directionalLights[0] = {{-0.7f, 0.15f, 0.8f}, {1.0f, 0.9f, 0.75f}, 0.75f};
    return lighting;
}

orc::Scene OracleLighting(const FrameLighting& lighting) {
    orc::Scene scene;
    scene.ambientColor = {lighting.ambientColor.x, lighting.ambientColor.y, lighting.ambientColor.z};
    scene.ambientIntensity = lighting.ambientIntensity;
    for (std::uint32_t index = 0; index < lighting.directionalLightCount; ++index) {
        const auto& light = lighting.directionalLights[index];
        scene.lights.push_back({{light.direction.x, light.direction.y, light.direction.z},
            {light.color.x, light.color.y, light.color.z}, light.intensity});
    }
    return scene;
}

// Analytic basis of the screen quad: U = +X, V = -Y, N = -Z. Mirrors reverse only
// their own parameter direction. This expectation does not use shader derivatives/frame code.
orc::Vec3 ExpectedNormal(std::array<std::uint8_t, 4> texel, double strength = 1.0,
        bool mirrorU = false, bool mirrorV = false) {
    return orc::Normalize({(texel[0] / 255.0 * 2.0 - 1.0) * strength * (mirrorU ? -1.0 : 1.0),
        (texel[1] / 255.0 * 2.0 - 1.0) * strength * (mirrorV ? 1.0 : -1.0),
        -(texel[2] / 255.0 * 2.0 - 1.0)});
}

void RequireOracle(const CapturedFrame& frame, const FrameLighting& lighting,
        const orc::Vec3& normal, SpecularParams specular = {}) {
    orc::Surface surface;
    surface.albedo = orc::Albedo({1, 1, 1}, {kBase.x, kBase.y, kBase.z});
    surface.specularIntensity = specular.intensity;
    surface.shininess = specular.shininess;
    const orc::Scene scene = OracleLighting(lighting);
    for (const auto& point : std::array<std::array<UINT, 2>, 5>{{
            {101, 97}, {273, 206}, {401, 311}, {566, 468}, {712, 108}}}) {
        const UINT x = point[0], y = point[1];
        const orc::Vec3 position{(x + 0.5) / 400.0 - 1.0, 1.0 - (y + 0.5) / 300.0, 0.5};
        const auto expected = orc::To8Bit(orc::Shade(scene, surface, position, normal));
        RequirePixel(frame, x, y, {expected[0], expected[1], expected[2], 255}, 1,
            "normal-mapped diffuse/specular matches independent world-space oracle");
    }
}

} // namespace

HOLLOW_TEST(NormalMap_DefaultMaterialAndZeroStrengthPreserveEveryPixel) {
    auto& renderer = Gpu().Renderer();
    const auto mesh = MakeQuadMesh(renderer, ScreenQuad());
    const auto plain = renderer.CreateMaterial(kBase, {}, kPointClamp);
    Require(!plain->HasNormalMap() && !plain->NormalMap(), "ordinary materials have no normal map");
    RequireEqual(plain->NormalStrength(), 1.0f, "authored normal strength default");
    const auto map = NormalTexture(renderer, kTilt);
    const auto disabled = Mapped(map, 0.0f);
    Require(disabled->HasNormalMap() && disabled->NormalMap() == map,
        "strength zero retains the authored normal resource");
    const auto lighting = ObliqueLight();
    const auto baseline = Capture(mesh, plain, lighting);
    const auto zero = Capture(mesh, disabled, lighting);
    Require(baseline.rgba == zero.rgba, "disabled normal mapping preserves every pixel exactly");
    RequireOracle(baseline, lighting, {0, 0, -1});
}

HOLLOW_TEST(NormalMap_FlatMapPreservesFrontalLighting) {
    auto& renderer = Gpu().Renderer();
    const auto mesh = MakeQuadMesh(renderer, ScreenQuad());
    const auto flat = NormalTexture(renderer, {128, 128, 255, 255});
    FrameLighting lighting;
    lighting.ambientIntensity = 0.1f;
    lighting.directionalLightCount = 1;
    lighting.directionalLights[0] = {{0, 0, 1}, {1, 1, 1}, 0.7f};
    const auto baseline = Capture(mesh, renderer.CreateMaterial(kBase), lighting);
    const auto mapped = Capture(mesh, Mapped(flat), lighting);
    Require(baseline.rgba == mapped.rgba,
        "neutral 8-bit normal preserves baseline pixels (its quantization is below one output step)");
}

HOLLOW_TEST(NormalMap_LinearTiltAndStrengthMatchIndependentLightingOracle) {
    auto& renderer = Gpu().Renderer();
    const auto mesh = MakeQuadMesh(renderer, ScreenQuad());
    const auto normal = NormalTexture(renderer, kTilt);
    const auto lighting = ObliqueLight();
    const auto baseline = Capture(mesh, renderer.CreateMaterial(kBase), lighting);
    for (const float strength : {0.25f, 1.0f, 2.0f}) {
        const auto frame = Capture(mesh, Mapped(normal, strength), lighting);
        RequireOracle(frame, lighting, ExpectedNormal(kTilt, strength));
        Require(std::abs(PixelAt(frame, 401, 311)[0] - PixelAt(baseline, 401, 311)[0]) > 5,
            "a tilted map visibly changes diffuse lighting");
    }
    // A second oracle pass ensures specular uses the mapped normal as well as Lambert diffuse.
    const SpecularParams glossy{0.18f, 24.0f};
    RequireOracle(Capture(mesh, Mapped(normal, 1.0f, glossy), lighting), lighting,
        ExpectedNormal(kTilt), glossy);
}

HOLLOW_TEST(NormalMap_MirroredUvAxesKeepTheirOwnHandedness) {
    auto& renderer = Gpu().Renderer();
    const auto material = Mapped(NormalTexture(renderer, kTilt));
    const auto lighting = ObliqueLight();
    for (const bool mirrorU : {false, true}) {
        for (const bool mirrorV : {false, true}) {
            Quad quad = ScreenQuad();
            if (mirrorU) { quad.u0 = 1.0f; quad.u1 = 0.0f; }
            if (mirrorV) { quad.v0 = 1.0f; quad.v1 = 0.0f; }
            RequireOracle(Capture(MakeQuadMesh(renderer, quad), material, lighting), lighting,
                ExpectedNormal(kTilt, 1.0, mirrorU, mirrorV));
        }
    }
}

HOLLOW_TEST(NormalMap_DegenerateUvParameterizationsKeepGeometricLightingFinite) {
    auto& renderer = Gpu().Renderer();
    const auto mapped = Mapped(NormalTexture(renderer, kTilt));
    const auto plain = renderer.CreateMaterial(kBase);
    const auto lighting = ObliqueLight();
    constexpr std::array<std::uint32_t, 6> indices{0, 1, 2, 0, 2, 3};
    for (int variant = 0; variant < 4; ++variant) {
        auto vertices = QuadVertices(ScreenQuad());
        for (auto& vertex : vertices) {
            if (variant == 0) vertex.uv = {0.5f, 0.5f}; // both derivatives zero
            if (variant == 1) vertex.uv[0] = 0.25f;     // U derivative zero
            if (variant == 2) {                         // nonzero, collinear derivatives
                const float t = vertex.position[0] + vertex.position[1];
                vertex.uv = {t, t};
            }
            if (variant == 3) {                         // numerically near singular
                const float u = vertex.uv[0], v = vertex.uv[1];
                vertex.uv = {u + v, u + v * 1.0000001f};
            }
            // Exercise the pre-existing derivative geometric fallback alongside a bad UV frame.
            vertex.normal = {0, 0, 0};
        }
        const auto mesh = renderer.CreateMesh(renderer.CreateVertexBuffer(vertices),
            renderer.CreateIndexBuffer(indices));
        const auto baseline = Capture(mesh, plain, lighting);
        const auto frame = Capture(mesh, mapped, lighting);
        // Keep the exact comparison, but identify the UV case and first offending pixel so
        // derivative precision regressions can be diagnosed from a test log alone.
        if (frame.rgba != baseline.rgba) {
            for (UINT y = 0; y < frame.height; ++y) {
                for (UINT x = 0; x < frame.width; ++x) {
                    RequirePixel(frame, x, y, PixelAt(baseline, x, y), 0,
                        "invalid UV variant " + std::to_string(variant)
                        + " returns the finite geometric normal exactly");
                }
            }
        }
        RequireOracle(frame, lighting, {0, 0, -1});
    }
}

HOLLOW_TEST(NormalMap_WellConditionedOffsetAndTiledUvsKeepMappedLighting) {
    auto& renderer = Gpu().Renderer();
    const auto mapped = Mapped(NormalTexture(renderer, kTilt));
    const auto lighting = ObliqueLight();
    const auto reference = Capture(MakeQuadMesh(renderer, ScreenQuad()), mapped, lighting);
    // All parameterizations have the same analytic U/V axes. The offset case leaves
    // only a few float ULPs per raster step, while the small/large repeats prove the
    // conditioning test concerns recoverable directions rather than absolute UV scale.
    for (const auto range : {std::array<float, 2>{1000.0f, 1001.0f},
            std::array<float, 2>{0.0f, 0.0001f}, std::array<float, 2>{-4000.0f, 4000.0f}}) {
        auto quad = ScreenQuad();
        quad.u0 = quad.v0 = range[0];
        quad.u1 = quad.v1 = range[1];
        const auto frame = Capture(MakeQuadMesh(renderer, quad), mapped, lighting);
        RequireOracle(frame, lighting, ExpectedNormal(kTilt));
        if (frame.rgba != reference.rgba) {
            for (UINT y = 0; y < frame.height; ++y) {
                for (UINT x = 0; x < frame.width; ++x) {
                    RequirePixel(frame, x, y, PixelAt(reference, x, y), 0,
                        "well-conditioned UV range " + std::to_string(range[0]) + ".."
                        + std::to_string(range[1]) + " retains mapped lighting");
                }
            }
        }
    }
}

HOLLOW_TEST(NormalMap_MaterialTransitionsAndInstancingLeaveNoDebugWarnings) {
    auto& renderer = Gpu().Renderer();
    const auto mapped = Mapped(NormalTexture(renderer, kTilt));
    const auto plain = renderer.CreateMaterial(kBase);
    Quad quad = ScreenQuad();
    quad.left = -0.45f; quad.right = 0.45f; quad.top = 0.45f; quad.bottom = -0.45f;
    const auto mesh = MakeQuadMesh(renderer, quad);
    std::array<RenderItem, 4> items{{Item(mesh, mapped), Item(mesh, mapped),
        Item(mesh, plain), Item(mesh)}};
    DirectX::XMStoreFloat4x4(&items[0].world, DirectX::XMMatrixTranslation(-0.5f, 0.5f, 0));
    DirectX::XMStoreFloat4x4(&items[1].world, DirectX::XMMatrixTranslation(0.5f, 0.5f, 0));
    DirectX::XMStoreFloat4x4(&items[2].world, DirectX::XMMatrixTranslation(-0.5f, -0.5f, 0));
    DirectX::XMStoreFloat4x4(&items[3].world, DirectX::XMMatrixTranslation(0.5f, -0.5f, 0));
    bool layerPresent = false;
    static_cast<void>(RendererTestAccess::TakeDebugMessages(renderer, layerPresent));
    const auto lighting = ObliqueLight();
    const auto frame = Gpu().Capture(items, {}, lighting);
    RequireEqual(RendererTestAccess::InstancedGroupCount(renderer), std::size_t{1},
        "normal maps work through the actual instanced draw path");
    RequirePixel(frame, 600, 150, PixelAt(frame, 200, 150), 0, "same mapped material in both instances");
    const auto unmapped = Capture(mesh, plain, lighting);
    RequirePixel(frame, 200, 450, PixelAt(unmapped, 400, 300), 0,
        "plain material following a mapped draw has no stale map");
    const auto materialless = Capture(mesh, {}, lighting);
    RequirePixel(frame, 600, 450, PixelAt(materialless, 400, 300), 0,
        "material-less draw following a map restores the default surface");
    const auto messages = RendererTestAccess::TakeDebugMessages(renderer, layerPresent);
    for (const auto& message : messages) {
        Require(false, "normal/albedo t2/t0 binding emitted a GPU debug warning: " + message);
    }
}

HOLLOW_TEST(NormalMap_ShadowPassStaysGeometryOnlyAcrossConsecutiveFrames) {
    auto& renderer = Gpu().Renderer();
    Require(RendererTestAccess::ShadowsAvailable(renderer), "shadow resources are available");
    const auto mesh = MakeQuadMesh(renderer, ScreenQuad());
    const auto plain = renderer.CreateMaterial(kBase);
    const auto mapped = Mapped(NormalTexture(renderer, kTilt));
    FrameMatrices frame;
    DirectX::XMStoreFloat4x4(&frame.projection, DirectX::XMMatrixPerspectiveFovLH(
        DirectX::XM_PI / 3.0f, static_cast<float>(kTargetWidth) / static_cast<float>(kTargetHeight), 0.1f, 20.0f));
    auto lighting = ObliqueLight();
    lighting.shadow = {true, 5.0f, 0.01f};
    Require(RendererTestAccess::PrepareFrameConstants(frame, lighting).shadowParams.x > 0.5f,
        "test frame actually uses directional shadows");
    bool layerPresent = false;
    static_cast<void>(RendererTestAccess::TakeDebugMessages(renderer, layerPresent));
    std::array<RenderItem, 1> items{{Item(mesh, plain)}};
    static_cast<void>(Gpu().Capture(items, frame, lighting));
    const auto baseline = RendererTestAccess::CaptureShadowMap(renderer);
    items[0].material = mapped;
    static_cast<void>(Gpu().Capture(items, frame, lighting));
    const auto withMap = RendererTestAccess::CaptureShadowMap(renderer);
    Require(baseline.depth == withMap.depth,
        "a normal map changes shading while every shadow depth remains identical");
    items[0].material = plain;
    static_cast<void>(Gpu().Capture(items, frame, lighting));
    for (const auto& message : RendererTestAccess::TakeDebugMessages(renderer, layerPresent)) {
        Require(false, "shadow t1 / normal t2 transitions emitted a GPU debug warning: " + message);
    }
}

HOLLOW_TEST(NormalMap_RejectsBadStrengthSrgbAndForeignDeviceResources) {
    auto& renderer = Gpu().Renderer();
    const auto normal = NormalTexture(renderer, kTilt);
    for (const float strength : {-1.0f, std::numeric_limits<float>::quiet_NaN(),
            std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()}) {
        RequireThrows<std::invalid_argument>([&] { static_cast<void>(Mapped(normal, strength)); },
            "normal strength must be finite and non-negative");
    }
    const auto srgb = renderer.CreateSolidTexture({128, 128, 255, 255});
    RequireThrows<std::invalid_argument>([&] { static_cast<void>(Mapped(srgb)); },
        "normal data must not be uploaded as an sRGB texture");
    WindowConfig config;
    config.title = "Hollow normal-map ownership test";
    config.width = 320; config.height = 240;
    Window window(Gpu().GetLogger(), config);
    D3D11Renderer other(Gpu().GetLogger(), window.Handle());
    const auto foreignNormal = NormalTexture(other, kTilt);
    RequireThrows<std::invalid_argument>([&] { static_cast<void>(Mapped(foreignNormal)); },
        "foreign device normal texture is rejected before drawing");
    const auto foreignMaterial = other.CreateMaterial(kBase, {}, kPointClamp, {}, foreignNormal);
    const auto mesh = MakeQuadMesh(renderer, ScreenQuad());
    RequireThrows<std::invalid_argument>([&] {
        static_cast<void>(Capture(mesh, foreignMaterial, ObliqueLight()));
    }, "foreign material with only a normal texture is rejected");
}

int main(int argc, char* argv[]) {
    return RunGpuSuite("HollowNormalMapRenderTests", argc, argv);
}
