// Real GPU tests of procedural sky direction, gradient, sun, depth and frame lifecycle.
// The double-precision reference constructs camera rays from angles rather than engine constants.
#include "Engine/Renderer/LightingMath.h"

#include "GpuTestSupport.h"
#include "LightingOracle.h"

#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <span>
#include <string>

using namespace hollow;
using namespace hollow::test;
using namespace DirectX;
namespace orc = hollow::test::oracle;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kFov = kPi / 3.0;
constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();
constexpr float kInf = std::numeric_limits<float>::infinity();

struct CameraSpec {
    float yaw = 0.0f;
    float pitch = 0.0f;
    XMFLOAT3 eye{};
};

orc::Vec3 Forward(const CameraSpec& camera) {
    return {std::sin(camera.yaw) * std::cos(camera.pitch), std::sin(camera.pitch),
        std::cos(camera.yaw) * std::cos(camera.pitch)};
}

FrameMatrices CameraFrame(const CameraSpec& camera, UINT width = kTargetWidth, UINT height = kTargetHeight) {
    const orc::Vec3 forward = Forward(camera);
    FrameMatrices frame;
    XMStoreFloat4x4(&frame.view, XMMatrixLookToLH(XMLoadFloat3(&camera.eye),
        XMVectorSet(static_cast<float>(forward.x), static_cast<float>(forward.y), static_cast<float>(forward.z), 0.0f),
        XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f)));
    XMStoreFloat4x4(&frame.projection, XMMatrixPerspectiveFovLH(static_cast<float>(kFov),
        static_cast<float>(width) / static_cast<float>(height), 0.2f, 500.0f));
    return frame;
}

orc::Vec3 RayAt(const CameraSpec& camera, UINT x, UINT y, UINT width, UINT height) {
    const double ndcX = (static_cast<double>(x) + 0.5) / width * 2.0 - 1.0;
    const double ndcY = 1.0 - (static_cast<double>(y) + 0.5) / height * 2.0;
    const orc::Vec3 right{std::cos(camera.yaw), 0.0, -std::sin(camera.yaw)};
    const orc::Vec3 up{-std::sin(camera.pitch) * std::sin(camera.yaw), std::cos(camera.pitch),
        -std::sin(camera.pitch) * std::cos(camera.yaw)};
    return orc::Normalize(Forward(camera)
        + right * (ndcX * std::tan(kFov * 0.5) * static_cast<double>(width) / height)
        + up * (ndcY * std::tan(kFov * 0.5)));
}

FrameLighting OutdoorLighting() {
    FrameLighting lighting;
    lighting.sky.enabled = true;
    return lighting;
}

Rgba ExpectedSky(const FrameLighting& lighting, const CameraSpec& camera, UINT x, UINT y,
        UINT width = kTargetWidth, UINT height = kTargetHeight) {
    const orc::Vec3 ray = RayAt(camera, x, y, width, height);
    const SkySettings& sky = lighting.sky;
    const double t = std::pow(std::clamp(ray.y, 0.0, 1.0), 0.65);
    const orc::Vec3 horizon = orc::DecodeSrgb({sky.horizonColor.x, sky.horizonColor.y, sky.horizonColor.z});
    const orc::Vec3 zenith = orc::DecodeSrgb({sky.zenithColor.x, sky.zenithColor.y, sky.zenithColor.z});
    orc::Vec3 color = horizon * (1.0 - t) + zenith * t;
    if (lighting.directionalLightCount > 0) {
        const auto& direction = lighting.directionalLights[0].direction;
        const orc::Vec3 sun = orc::Normalize({-direction.x, -direction.y, -direction.z});
        if (sun.y > 0.0) {
            const double cosine = std::clamp(orc::Dot(ray, sun), 0.0, 1.0);
            const double radius = 1.0 - std::cos(sky.sunSizeDegrees * kPi / 180.0);
            const double ramp = std::clamp((cosine - (1.0 - radius * 1.4)) / (radius * 0.6), 0.0, 1.0);
            const double disc = ramp * ramp * (3.0 - 2.0 * ramp);
            const double glow = 0.15 * std::pow(cosine, 24.0) + 0.02 * std::pow(cosine, 4.0);
            color = color + orc::DecodeSrgb({sky.sunColor.x, sky.sunColor.y, sky.sunColor.z})
                * (sky.sunIntensity * (glow + disc));
        }
    }
    const auto bytes = orc::To8Bit(orc::EncodeSrgb(color));
    return {bytes[0], bytes[1], bytes[2], 255};
}

void RequireSkyProbes(const CapturedFrame& frame, const FrameLighting& lighting, const CameraSpec& camera) {
    for (const std::array<UINT, 2> fraction : {std::array<UINT, 2>{1, 1}, {3, 1}, {2, 2}, {1, 3}, {3, 3}}) {
        const UINT x = frame.width * fraction[0] / 4;
        const UINT y = frame.height * fraction[1] / 4;
        RequirePixel(frame, x, y, ExpectedSky(lighting, camera, x, y, frame.width, frame.height), 2,
            "sky matches camera ray and independent linear-light gradient");
    }
}

} // namespace

HOLLOW_TEST(Sky_DisabledPreservesTheClearColorAndIgnoresUnusedSettings) {
    FrameLighting lighting;
    lighting.sky = {false, {kNaN, -1.0f, kInf}, {kNaN, kNaN, kNaN}, {kNaN, kNaN, kNaN}, kNaN, kNaN};
    RequireOk(ValidateLighting(lighting));
    const auto frame = Gpu().Capture({}, {}, lighting);
    for (const std::array<UINT, 2> pixel : {std::array<UINT, 2>{0, 0}, {400, 300}, {799, 599}}) {
        RequirePixel(frame, pixel[0], pixel[1], kClearPixel, 0, "disabled sky keeps the exact clear pixel");
    }
    const FrameConstants constants = RendererTestAccess::PrepareFrameConstants({}, lighting);
    RequireEqual(constants.skyHorizonColor.w, 0.0f, "sky pass is disabled");
    RequireEqual(constants.skyRayForward.x + constants.skyRayForward.y + constants.skyRayForward.z,
        0.0f, "no sky rays are derived for a disabled sky");
}

HOLLOW_TEST(Sky_ValidatesOnlyEnabledColorsSunAndCameraSettings) {
    const auto reject = [](const SkySettings& sky, const char* field) {
        FrameLighting lighting;
        lighting.sky = sky;
        RequireError(ValidateLighting(lighting), ErrorCode::InvalidArgument, field);
    };
    for (const float invalid : {kNaN, kInf, -0.1f, 1.1f}) {
        SkySettings sky{true};
        sky.horizonColor.x = invalid;
        reject(sky, "Sky color");
        sky = SkySettings{true};
        sky.zenithColor.y = invalid;
        reject(sky, "Sky color");
        sky = SkySettings{true};
        sky.sunColor.z = invalid;
        reject(sky, "Sky color");
    }
    for (const float invalid : {kNaN, kInf, -0.1f, 10.1f}) {
        SkySettings sky{true};
        sky.sunIntensity = invalid;
        reject(sky, "Sky sun intensity");
    }
    for (const float invalid : {kNaN, kInf, 0.0f, 0.049f, 5.1f}) {
        SkySettings sky{true};
        sky.sunSizeDegrees = invalid;
        reject(sky, "Sky sun size");
    }
    FrameLighting lighting = OutdoorLighting();
    FrameMatrices invalid;
    FrameConstants constants = RequireValue(BuildFrameConstants(lighting, invalid.view));
    RequireError(ApplySkyCamera(constants, invalid), ErrorCode::InvalidArgument, "Sky requires");
    invalid = CameraFrame({});
    invalid.projection._43 = 0.0f; // singular perspective projection
    RequireError(ApplySkyCamera(constants, invalid), ErrorCode::InvalidArgument, "invertible");
    for (const std::array<int, 2> entry : {std::array<int, 2>{0, 2}, {1, 2}, {3, 0}, {3, 1}}) {
        for (const float malformed : {-0.1f, 0.1f}) {
            invalid = CameraFrame({});
            invalid.projection.m[entry[0]][entry[1]] = malformed;
            RequireError(ApplySkyCamera(constants, invalid), ErrorCode::InvalidArgument, "Sky requires");
        }
    }
    FrameMatrices supported = CameraFrame({});
    RequireOk(ApplySkyCamera(constants, supported));
    // An ordinary off-center frustum shifts _31/_32, which still has a linear ray basis.
    XMStoreFloat4x4(&supported.projection, XMMatrixPerspectiveOffCenterLH(-0.15f, 0.25f,
        -0.1f, 0.18f, 0.2f, 500.0f));
    RequireOk(ApplySkyCamera(constants, supported));
    lighting.sky.sunIntensity = 10.0f;
    lighting.sky.sunSizeDegrees = 5.0f;
    RequireOk(ValidateLighting(lighting));
    lighting.sky.sunIntensity = 0.0f;
    lighting.sky.sunSizeDegrees = 0.05f;
    RequireOk(ValidateLighting(lighting));
}

HOLLOW_TEST(Sky_GradientTracksPitchAndIsIndependentOfPlayerPosition) {
    const FrameLighting lighting = OutdoorLighting();
    for (const CameraSpec camera : {CameraSpec{0.0f, 0.0f}, {0.7f, 0.45f}, {-0.8f, -0.25f}}) {
        const auto frame = Gpu().Capture({}, CameraFrame(camera), lighting);
        RequireSkyProbes(frame, lighting, camera);
    }
    const CameraSpec origin{0.45f, 0.22f};
    const CameraSpec moved{0.45f, 0.22f, {1200.0f, 40.0f, -900.0f}};
    const auto first = Gpu().Capture({}, CameraFrame(origin), lighting);
    const auto translated = Gpu().Capture({}, CameraFrame(moved), lighting);
    for (UINT y = 0; y < kTargetHeight; y += 29) {
        for (UINT x = 0; x < kTargetWidth; x += 37) {
            RequirePixel(translated, x, y, PixelAt(first, x, y), 1, "translation never moves the sky");
        }
    }
}

HOLLOW_TEST(Sky_SunFollowsTheFirstDirectionalLightAndCameraRotation) {
    FrameLighting lighting = OutdoorLighting();
    lighting.sky.sunIntensity = 0.45f;
    const CameraSpec facing{0.3f, 0.2f};
    const orc::Vec3 sun = Forward(facing);
    lighting.directionalLightCount = 2;
    lighting.directionalLights[0].direction = {static_cast<float>(-sun.x), static_cast<float>(-sun.y), static_cast<float>(-sun.z)};
    lighting.directionalLights[1].direction = {0.0f, -1.0f, 0.0f};
    for (const CameraSpec camera : {facing, CameraSpec{facing.yaw + 0.5f, facing.pitch},
            CameraSpec{facing.yaw + static_cast<float>(kPi), facing.pitch}}) {
        const auto frame = Gpu().Capture({}, CameraFrame(camera), lighting);
        RequireSkyProbes(frame, lighting, camera);
        RequirePixel(frame, 400, 300, ExpectedSky(lighting, camera, 400, 300), 2,
            "sun direction follows the first light as the camera rotates");
    }
    const auto sunFrame = Gpu().Capture({}, CameraFrame(facing), lighting);
    lighting.directionalLightCount = 0;
    const auto gradient = Gpu().Capture({}, CameraFrame(facing), lighting);
    Require(PixelAt(sunFrame, 400, 300)[0] > PixelAt(gradient, 400, 300)[0] + 30,
        "a visible sun disc must actually be drawn, rather than silently falling back to the gradient");
}

HOLLOW_TEST(Sky_RendersBehindWorldGeometryAndRestoresDepthTesting) {
    const FrameLighting lighting = OutdoorLighting();
    Quad nearQuad;
    nearQuad.depth = 2.0f;
    nearQuad.color = {0.3f, 0.65f, 0.2f, 1.0f};
    Quad farQuad = nearQuad;
    farQuad.depth = 4.0f;
    farQuad.color = {0.8f, 0.1f, 0.1f, 1.0f};
    RenderItem nearItem;
    nearItem.mesh = MakeQuadMesh(Gpu().Renderer(), nearQuad);
    RenderItem farItem;
    farItem.mesh = MakeQuadMesh(Gpu().Renderer(), farQuad);
    const std::array<RenderItem, 2> items{nearItem, farItem};
    const auto frame = Gpu().Capture(items, CameraFrame({}), lighting);
    RequirePixel(frame, 400, 300, {77, 166, 51, 255}, 1,
        "sky writes no depth, and the farther quad cannot overwrite the nearer one");
    RequirePixel(frame, 100, 100, ExpectedSky(lighting, {}, 100, 100), 2, "sky remains visible around world geometry");
    const auto clear = Gpu().Capture({});
    RequirePixel(clear, 400, 300, kClearPixel, 0, "disabling sky restores the next frame's ordinary background");
}

HOLLOW_TEST(Sky_SurvivesResizeAndPostProcessingWithoutDebugWarnings) {
    auto& renderer = Gpu().Renderer();
    const FrameLighting lighting = OutdoorLighting();
    const CameraSpec camera{0.2f, 0.15f};
    bool layerPresent = false;
    static_cast<void>(RendererTestAccess::TakeDebugMessages(renderer, layerPresent));
    RendererTestAccess::Resize(renderer, 317, 239);
    const FrameMatrices matrices = CameraFrame(camera, 317, 239);
    RequireOk(renderer.SetPostProcess({false, 0.0f, 1.0f}));
    const auto direct = RendererTestAccess::Capture(renderer, kClearColor, {}, matrices, lighting);
    RequireSkyProbes(direct, lighting, camera);
    RequireOk(renderer.SetPostProcess({true, 0.0f, 1.0f}));
    const auto processed = RendererTestAccess::Capture(renderer, kClearColor, {}, matrices, lighting);
    for (UINT y = 0; y < processed.height; y += 17) {
        for (UINT x = 0; x < processed.width; x += 19) {
            RequirePixel(processed, x, y, PixelAt(direct, x, y), 1, "identity post-processing includes the sky");
        }
    }
    RequireOk(renderer.SetPostProcess({false, 0.0f, 1.0f}));
    RendererTestAccess::Resize(renderer, kTargetWidth, kTargetHeight);
    RequireSkyProbes(Gpu().Capture({}, CameraFrame(camera), lighting), lighting, camera);
    const auto messages = RendererTestAccess::TakeDebugMessages(renderer, layerPresent);
    Require(messages.empty(), messages.empty() ? "no D3D11 warnings" : messages.front());
}

int main(int argc, char** argv) {
    return RunGpuSuite("HollowSkyRenderTests", argc, argv);
}
