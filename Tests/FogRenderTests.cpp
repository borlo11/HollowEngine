// Independent expectations for atmospheric perspective, including real GPU readback. The
// reference below uses only the public fog equation and double precision, not engine packing.
#include "Engine/Renderer/LightingMath.h"

#include "GpuTestSupport.h"
#include "LightingOracle.h"

#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>

using namespace hollow;
using namespace hollow::test;
using namespace DirectX;
namespace orc = hollow::test::oracle;

namespace {

constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();
constexpr float kInf = std::numeric_limits<float>::infinity();
constexpr std::array<float, 4> kSurface{0.28f, 0.42f, 0.17f, 0.4f};

FrameLighting FogLighting() {
    FrameLighting lighting;
    lighting.fog = {true, {0.66f, 0.72f, 0.78f}, 30.0f, 130.0f};
    return lighting;
}

FrameMatrices OrthographicFrame(float cameraX = 0.0f) {
    FrameMatrices frame;
    XMStoreFloat4x4(&frame.view, XMMatrixTranslation(-cameraX, 0.0f, 0.0f));
    XMStoreFloat4x4(&frame.projection, XMMatrixScaling(0.01f, 0.01f, 0.005f));
    return frame;
}

RenderItem SurfaceAt(float depth) {
    Quad quad;
    quad.left = -0.85f;
    quad.right = 0.85f;
    quad.top = 0.85f;
    quad.bottom = -0.85f;
    quad.depth = 0.0f;
    quad.color = kSurface;
    RenderItem item;
    item.mesh = MakeQuadMesh(Gpu().Renderer(), quad);
    XMStoreFloat4x4(&item.world,
        XMMatrixScaling(100.0f, 100.0f, 1.0f) * XMMatrixTranslation(0.0f, 0.0f, depth));
    return item;
}

// With the orthographic frame above each pixel spans 0.25 world units horizontally and
// 1/3 vertically. Moving the camera translates the visible world but not radial distance.
orc::Vec3 PositionAt(UINT x, UINT y, double depth, double cameraX = 0.0) {
    return {((static_cast<double>(x) + 0.5) / 400.0 - 1.0) * 100.0 + cameraX,
        (1.0 - (static_cast<double>(y) + 0.5) / 300.0) * 100.0, depth};
}

Rgba ExpectedFog(const FrameLighting& lighting, orc::Vec3 position, orc::Vec3 camera = {}) {
    const orc::Vec3 surface = orc::DecodeSrgb({kSurface[0], kSurface[1], kSurface[2]});
    const FogSettings& fog = lighting.fog;
    double amount = 0.0;
    if (fog.enabled) {
        const double relative = (orc::Length(position - camera) - fog.startDistance)
            / (static_cast<double>(fog.endDistance) - fog.startDistance);
        const double ramp = std::clamp(relative, 0.0, 1.0);
        amount = ramp * ramp * (3.0 - 2.0 * ramp);
    }
    const orc::Vec3 fogColor = fog.enabled
        ? orc::DecodeSrgb({fog.color.x, fog.color.y, fog.color.z}) : orc::Vec3{};
    const auto bytes = orc::To8Bit(orc::EncodeSrgb(surface * (1.0 - amount) + fogColor * amount));
    return {bytes[0], bytes[1], bytes[2], 102};
}

} // namespace

HOLLOW_TEST(Fog_ConstantsDecodeColorAndPackRadialDistances) {
    const FrameLighting lighting = FogLighting();
    const FrameConstants constants = RequireValue(BuildFrameConstants(lighting, OrthographicFrame(7.0f).view));
    RequireEqual(constants.fogParams.x, 1.0f, "fog is enabled explicitly");
    RequireEqual(constants.fogParams.y, 30.0f, "start in world units");
    RequireNear(constants.fogParams.z, 0.01, 1e-8, "inverse range");
    RequireEqual(constants.fogParams.w, 0.0f, "parameter padding is zero");
    RequireNear(constants.fogColor.x, orc::DecodeSrgb(0.66), 1e-7, "red is decoded to linear");
    RequireNear(constants.fogColor.y, orc::DecodeSrgb(0.72), 1e-7, "green is decoded to linear");
    RequireNear(constants.fogColor.z, orc::DecodeSrgb(0.78), 1e-7, "blue is decoded to linear");
    RequireEqual(constants.fogColor.w, 0.0f, "color padding is zero");
    RequireNear(constants.cameraPosition.x, 7.0, 1e-6, "distance uses the camera from the view");
}

HOLLOW_TEST(Fog_DisabledSettingsAreIgnoredAndNeverReachTheShader) {
    FrameLighting lighting;
    lighting.fog = {false, {kNaN, -1.0f, kInf}, kNaN, -10.0f};
    RequireOk(ValidateLighting(lighting));
    const FrameConstants constants = RequireValue(BuildFrameConstants(lighting, OrthographicFrame().view));
    for (const float value : {constants.fogColor.x, constants.fogColor.y, constants.fogColor.z,
            constants.fogColor.w, constants.fogParams.x, constants.fogParams.y,
            constants.fogParams.z, constants.fogParams.w}) {
        RequireEqual(value, 0.0f, "disabled settings become all-zero constants");
    }
    const std::array<RenderItem, 1> items{SurfaceAt(170.0f)};
    const CapturedFrame frame = Gpu().Capture(items, OrthographicFrame(), lighting);
    RequirePixel(frame, 400, 300, {71, 107, 43, 102}, 1, "disabled fog preserves authored RGBA");
}

HOLLOW_TEST(Fog_InvalidEnabledSettingsAreRejectedBeforeDrawing) {
    const auto reject = [](FogSettings fog, const char* field) {
        FrameLighting lighting;
        lighting.fog = fog;
        RequireError(ValidateLighting(lighting), ErrorCode::InvalidArgument, field);
        RequireError(BuildFrameConstants(lighting, OrthographicFrame().view), ErrorCode::InvalidArgument, field);
    };
    for (const float bad : {-1.0f, kNaN, kInf, 1.01f}) {
        for (int component = 0; component < 3; ++component) {
            FogSettings fog{true};
            if (component == 0) fog.color.x = bad;
            if (component == 1) fog.color.y = bad;
            if (component == 2) fog.color.z = bad;
            reject(fog, "Fog color");
        }
    }
    for (const float bad : {-1.0f, kNaN, kInf, kMaxFogDistance * 2.0f}) {
        FogSettings fog{true};
        fog.startDistance = bad;
        reject(fog, "Fog start distance");
    }
    for (const float bad : {-1.0f, kNaN, kInf, 30.0f, 29.0f, 30.0001f, kMaxFogDistance * 2.0f}) {
        FogSettings fog{true};
        fog.endDistance = bad;
        reject(fog, "Fog end distance");
    }
    FrameLighting limits;
    limits.fog = {true, {0.0f, 1.0f, 0.5f}, 0.0f, kMaxFogDistance};
    RequireOk(ValidateLighting(limits));
    limits.fog.endDistance = kMinFogRange;
    RequireOk(ValidateLighting(limits));
}

HOLLOW_TEST(Fog_NearMidAndFarPixelsMatchIndependentLinearLightOracle) {
    const FrameLighting lighting = FogLighting();
    for (const float depth : {10.0f, 80.0f, 170.0f}) {
        const std::array<RenderItem, 1> items{SurfaceAt(depth)};
        const CapturedFrame frame = Gpu().Capture(items, OrthographicFrame(), lighting);
        for (const std::array<UINT, 2> pixel : {std::array<UINT, 2>{400, 300}, {650, 300}, {400, 120}}) {
            RequirePixel(frame, pixel[0], pixel[1],
                ExpectedFog(lighting, PositionAt(pixel[0], pixel[1], depth)), 2,
                "radial fog at world depth " + std::to_string(depth));
        }
        RequirePixel(frame, 20, 20, kClearPixel, 0, "fog leaves the clear background untouched");
    }
}

HOLLOW_TEST(Fog_CameraTranslationAndToggleDoNotLeakFrameState) {
    FrameLighting lighting = FogLighting();
    const std::array<RenderItem, 1> items{SurfaceAt(80.0f)};
    for (const bool enabled : {true, false, true, false}) {
        lighting.fog.enabled = enabled;
        const CapturedFrame frame = Gpu().Capture(items, OrthographicFrame(12.0f), lighting);
        for (const std::array<UINT, 2> pixel : {std::array<UINT, 2>{400, 300}, {600, 200}}) {
            RequirePixel(frame, pixel[0], pixel[1],
                ExpectedFog(lighting, PositionAt(pixel[0], pixel[1], 80.0, 12.0), {12.0, 0.0, 0.0}),
                2, "fog toggle and translated camera use current-frame settings");
        }
    }
}

int main(int argc, char** argv) {
    return RunGpuSuite("HollowFogRenderTests", argc, argv);
}
