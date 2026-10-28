#include "Engine/Renderer/LightingMath.h"

#include "Engine/Assets/MipChain.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <utility>

namespace hollow {
namespace {

Error Invalid(std::string message) {
    return MakeError(ErrorCode::InvalidArgument, std::move(message));
}

bool IsFiniteNonNegative(float value) noexcept {
    return std::isfinite(value) && value >= 0.0f;
}

bool AllFinite(const DirectX::XMFLOAT4X4& matrix) noexcept {
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            if (!std::isfinite(matrix.m[row][column])) {
                return false;
            }
        }
    }
    return true;
}

Result<void> ValidateColor(const DirectX::XMFLOAT3& color, const std::string& what) {
    if (!IsFiniteNonNegative(color.x) || !IsFiniteNonNegative(color.y) || !IsFiniteNonNegative(color.z)) {
        return Invalid(what + " color must be finite and non-negative.");
    }
    return {};
}

Result<void> ValidateIntensity(float intensity, const std::string& what) {
    if (!IsFiniteNonNegative(intensity) || intensity > kMaxLightIntensity) {
        return Invalid(what + " intensity must be a finite number between 0 and "
            + std::to_string(static_cast<int>(kMaxLightIntensity)) + " (got "
            + std::to_string(intensity) + ").");
    }
    return {};
}

// Length of the direction in double precision: squaring a float near its maximum would overflow
// a float but not a double.
double LengthOf(const DirectX::XMFLOAT3& vector) noexcept {
    const double x = vector.x;
    const double y = vector.y;
    const double z = vector.z;
    return std::sqrt(x * x + y * y + z * z);
}

} // namespace

Result<void> ValidateSpecular(const SpecularParams& specular) {
    if (!IsFiniteNonNegative(specular.intensity) || specular.intensity > kMaxSpecularIntensity) {
        return Invalid("Specular intensity must be a finite number between 0 and "
            + std::to_string(static_cast<int>(kMaxSpecularIntensity)) + " (got "
            + std::to_string(specular.intensity) + ").");
    }
    if (!std::isfinite(specular.shininess) || specular.shininess < kMinShininess
            || specular.shininess > kMaxShininess) {
        return Invalid("Shininess must be a finite number between "
            + std::to_string(static_cast<int>(kMinShininess)) + " and "
            + std::to_string(static_cast<int>(kMaxShininess)) + " (got "
            + std::to_string(specular.shininess) + ").");
    }
    return {};
}

Result<DirectionalShadowTransform> BuildDirectionalShadowMatrix(const DirectX::XMFLOAT3& lightDirection,
        const FrameMatrices& frame, float maxDistance, std::uint32_t resolution) {
    using namespace DirectX;
    // The same rule as ValidateLighting and BuildFrameConstants (length in double, any finite non-zero length),
    // so that every light direction the lighting accepts also gets its shadow.
    const double length = LengthOf(lightDirection);
    if (!std::isfinite(length) || !(length > 0.0)) {
        return Invalid("Directional shadow: the light direction must be finite and not zero.");
    }
    if (auto matrices = ValidateFrameMatrices(frame); !matrices) {
        return Invalid("Directional shadow: " + matrices.GetError().message);
    }
    if (!std::isfinite(maxDistance) || !(maxDistance > 0.0f)) {
        return Invalid("Directional shadow: the maximum distance must be finite and positive.");
    }
    if (resolution < 16) {
        return Invalid("Directional shadow: the shadow map is too small.");
    }

    // A left-handed perspective projection for row vectors (XMMatrixPerspectiveFovLH): m11 = 1/(aspect *
    // tan(fov/2)), m22 = 1/tan(fov/2), m33 = f/(f-n), m43 = -n*f/(f-n), m34 = 1, everything else zero.
    const XMFLOAT4X4& p = frame.projection;
    constexpr float kTolerance = 1.0e-6f;
    const float offDiagonal[] = {p._12, p._13, p._14, p._21, p._23, p._24, p._31, p._32, p._41, p._42};
    bool perspective = p._11 > 0.0f && p._22 > 0.0f && std::abs(p._34 - 1.0f) <= kTolerance
        && std::abs(p._44) <= kTolerance && p._33 > 0.0f;
    for (const float value : offDiagonal) {
        perspective = perspective && std::abs(value) <= kTolerance;
    }
    if (!perspective) {
        return Invalid("Directional shadow: the projection is not a left-handed perspective projection.");
    }
    // m33 stores f/(f-n) in a float: for a very distant far plane it rounds to exactly 1, and f is then only
    // known to be "very far" (the maximum shadow distance limits the slice in that case).
    const double nearPlane = -static_cast<double>(p._43) / p._33;
    const double farPlane = p._33 == 1.0f ? std::numeric_limits<double>::infinity()
        : -static_cast<double>(p._43) / (static_cast<double>(p._33) - 1.0);
    if (!std::isfinite(nearPlane) || std::isnan(farPlane) || !(nearPlane > 0.0) || !(farPlane > nearPlane)) {
        return Invalid("Directional shadow: the projection has no usable near and far plane.");
    }
    const double sliceFar = std::min(farPlane, static_cast<double>(maxDistance));
    if (!(sliceFar > nearPlane)) {
        return Invalid("Directional shadow: the maximum distance does not reach past the near plane.");
    }

    auto position = CameraPositionFromView(frame.view);
    if (!position) {
        return Invalid("Directional shadow: " + position.GetError().message);
    }
    // Viewing direction in world space: the view-space +Z axis is the third column of the rotation part.
    const double forwardX = frame.view._13;
    const double forwardY = frame.view._23;
    const double forwardZ = frame.view._33;
    const double forwardLength = std::sqrt(forwardX * forwardX + forwardY * forwardY + forwardZ * forwardZ);
    if (!std::isfinite(forwardLength) || !(forwardLength > 1.0e-6)) {
        return Invalid("Directional shadow: the view matrix has no viewing direction.");
    }

    // Bounding sphere of the frustum slice [near, sliceFar]: the center on the view axis equally far from
    // the near and far corners (or at the far plane if that point lies beyond it).
    const double tanX = 1.0 / p._11;
    const double tanY = 1.0 / p._22;
    const double t = tanX * tanX + tanY * tanY;
    const double centerDistance = std::min(0.5 * (1.0 + t) * (sliceFar + nearPlane), sliceFar);
    const double farRadius = std::sqrt(sliceFar * sliceFar * t + (sliceFar - centerDistance) * (sliceFar - centerDistance));
    const double nearRadius = std::sqrt(nearPlane * nearPlane * t + (centerDistance - nearPlane) * (centerDistance - nearPlane));
    // Snapping the center moves the map by up to half a texel along each axis; padding the radius by a little
    // more than one texel's worth keeps the whole sphere inside the map after the snap.
    const double radius = std::max(farRadius, nearRadius) * (1.0 + 2.0 / static_cast<double>(resolution));

    const XMVECTOR center = XMVectorSet(
        static_cast<float>(position.Value().x + forwardX / forwardLength * centerDistance),
        static_cast<float>(position.Value().y + forwardY / forwardLength * centerDistance),
        static_cast<float>(position.Value().z + forwardZ / forwardLength * centerDistance), 1.0f);

    // Light orientation without any translation, so that "snapping" a coordinate in this space moves the
    // map by whole texels in the world, whatever the camera does.
    // Normalized in double: squaring a float component overflows above about 1.8e19.
    const XMVECTOR direction = XMVectorSet(static_cast<float>(lightDirection.x / length),
        static_cast<float>(lightDirection.y / length), static_cast<float>(lightDirection.z / length), 0.0f);
    XMVECTOR up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
    if (std::abs(XMVectorGetX(XMVector3Dot(direction, up))) > 0.95f) {
        up = XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f);
    }
    const XMMATRIX lightView = XMMatrixLookToLH(XMVectorZero(), direction, up);
    const XMVECTOR centerInLight = XMVector3TransformCoord(center, lightView);

    const double texel = 2.0 * radius / static_cast<double>(resolution);
    const double snappedX = std::round(static_cast<double>(XMVectorGetX(centerInLight)) / texel) * texel;
    const double snappedY = std::round(static_cast<double>(XMVectorGetY(centerInLight)) / texel) * texel;
    const double centerZ = XMVectorGetZ(centerInLight);
    // One extra radius toward the light for casters outside the sphere; the sphere itself is behind it.
    const double depthNear = centerZ - 2.0 * radius;
    const double depthFar = centerZ + radius;
    // The bounds as the projection will see them (floats). Far from the origin, or for a microscopic slice, the
    // float spacing is no longer small against the volume: the bounds round to the same value (DirectXMath asserts
    // on that in Debug builds) or to a volume of the wrong size. Both are refused here: every extent must be at
    // least 1e-4 and within 1 % of its intended size.
    const float left = static_cast<float>(snappedX - radius);
    const float right = static_cast<float>(snappedX + radius);
    const float bottom = static_cast<float>(snappedY - radius);
    const float top = static_cast<float>(snappedY + radius);
    const float nearZ = static_cast<float>(depthNear);
    const float farZ = static_cast<float>(depthFar);
    const auto representable = [](float low, float high, double intended) {
        const double extent = static_cast<double>(high) - static_cast<double>(low);
        return extent > 1.0e-4 && std::abs(extent - intended) <= 0.01 * intended;
    };
    if (!representable(left, right, 2.0 * radius) || !representable(bottom, top, 2.0 * radius)
            || !representable(nearZ, farZ, depthFar - depthNear)) {
        return Invalid("Directional shadow: the shadow volume cannot be represented (extreme camera values).");
    }
    const XMMATRIX projection = XMMatrixOrthographicOffCenterLH(left, right, bottom, top, nearZ, farZ);

    DirectionalShadowTransform result;
    XMStoreFloat4x4(&result.viewProjection, lightView * projection);
    result.depthRange = static_cast<float>(depthFar - depthNear);
    result.texelWorldSize = static_cast<float>(texel);
    if (!AllFinite(result.viewProjection) || !std::isfinite(result.depthRange) || !(result.depthRange > 0.0f)
            || !std::isfinite(result.texelWorldSize) || !(result.texelWorldSize > 0.0f)) {
        return Invalid("Directional shadow: the shadow transform is not finite (extreme camera values).");
    }
    return result;
}

bool ApplyDirectionalShadow(FrameConstants& constants, const FrameMatrices& frame, const FrameLighting& lighting) {
    constants.shadowViewProjection = DirectX::XMFLOAT4X4{};
    constants.shadowParams = DirectX::XMFLOAT4{};
    if (!lighting.shadow.enabled || lighting.directionalLightCount == 0) {
        return false;
    }
    const auto transform = BuildDirectionalShadowMatrix(lighting.directionalLights[0].direction, frame,
        lighting.shadow.maxDistance, lighting.shadow.resolution);
    if (!transform) {
        return false;
    }
    constants.shadowViewProjection = transform.Value().viewProjection;
    constants.shadowParams = {1.0f, lighting.shadow.depthBias / transform.Value().depthRange,
        transform.Value().texelWorldSize, 1.0f / static_cast<float>(lighting.shadow.resolution)};
    return true;
}

Result<void> ValidateLighting(const FrameLighting& lighting) {
    if (!std::isfinite(lighting.timeSeconds) || std::abs(lighting.timeSeconds) > 1.0e6f) {
        return Invalid("Frame time must be finite and within +/-1000000 seconds.");
    }
    if (lighting.hemisphere.enabled) {
        for (const auto& color : {lighting.hemisphere.skyColor, lighting.hemisphere.groundColor}) {
            if (auto valid = ValidateColor(color, "Hemisphere ambient"); !valid) return valid;
            if (color.x > 1 || color.y > 1 || color.z > 1) return Invalid("Hemisphere colors must be in [0,1].");
        }
        if (auto valid = ValidateIntensity(lighting.hemisphere.intensity, "Hemisphere ambient"); !valid) return valid;
    }
    if (auto ambient = ValidateColor(lighting.ambientColor, "Ambient"); !ambient) {
        return ambient;
    }
    if (auto ambient = ValidateIntensity(lighting.ambientIntensity, "Ambient"); !ambient) {
        return ambient;
    }
    if (lighting.directionalLightCount > kMaxDirectionalLights) {
        return Invalid("At most " + std::to_string(kMaxDirectionalLights)
            + " directional lights are supported (got "
            + std::to_string(lighting.directionalLightCount) + ").");
    }
    for (std::uint32_t index = 0; index < lighting.directionalLightCount; ++index) {
        const DirectionalLight& light = lighting.directionalLights[index];
        const std::string name = "Directional light " + std::to_string(index);
        const double length = LengthOf(light.direction);
        if (!std::isfinite(length) || !(length > 0.0)) {
            return Invalid(name + ": direction must be finite and not zero.");
        }
        if (auto color = ValidateColor(light.color, name); !color) {
            return color;
        }
        if (auto intensity = ValidateIntensity(light.intensity, name); !intensity) {
            return intensity;
        }
    }
    if (lighting.shadow.enabled) {
        const auto resolution = lighting.shadow.resolution;
        if (resolution != 512 && resolution != 1024 && resolution != 2048 && resolution != 4096) {
            return Invalid("Shadow resolution must be 512, 1024, 2048 or 4096.");
        }
        const float distance = lighting.shadow.maxDistance;
        if (!std::isfinite(distance) || !(distance > 0.0f) || distance > kMaxShadowDistance) {
            return Invalid("Shadow maximum distance must be a finite number above 0 and at most "
                + std::to_string(static_cast<int>(kMaxShadowDistance)) + " (got " + std::to_string(distance) + ").");
        }
        const float bias = lighting.shadow.depthBias;
        if (!std::isfinite(bias) || bias < 0.0f || bias > kMaxShadowDepthBias) {
            return Invalid("Shadow depth bias must be a finite number between 0 and "
                + std::to_string(static_cast<int>(kMaxShadowDepthBias)) + " (got " + std::to_string(bias) + ").");
        }
    }
    if (lighting.fog.enabled) {
        const auto& fog = lighting.fog;
        if (auto color = ValidateColor(fog.color, "Fog"); !color) {
            return color;
        }
        if (fog.color.x > 1.0f || fog.color.y > 1.0f || fog.color.z > 1.0f) {
            return Invalid("Fog color must be between 0 and 1 in every component.");
        }
        if (!std::isfinite(fog.startDistance) || fog.startDistance < 0.0f
                || fog.startDistance > kMaxFogDistance) {
            return Invalid("Fog start distance must be finite, non-negative and at most "
                + std::to_string(static_cast<int>(kMaxFogDistance)) + ".");
        }
        if (!std::isfinite(fog.endDistance) || fog.endDistance > kMaxFogDistance
                || fog.endDistance - fog.startDistance < kMinFogRange) {
            return Invalid("Fog end distance must be finite, at most "
                + std::to_string(static_cast<int>(kMaxFogDistance))
                + " and at least " + std::to_string(kMinFogRange) + " past the start distance.");
        }
    }
    if (lighting.sky.enabled) {
        const auto& sky = lighting.sky;
        for (const auto& color : {sky.horizonColor, sky.zenithColor, sky.sunColor}) {
            if (auto valid = ValidateColor(color, "Sky"); !valid) {
                return valid;
            }
            if (color.x > 1.0f || color.y > 1.0f || color.z > 1.0f) {
                return Invalid("Sky color must be between 0 and 1 in every component.");
            }
        }
        if (!std::isfinite(sky.sunIntensity) || sky.sunIntensity < 0.0f || sky.sunIntensity > 10.0f) {
            return Invalid("Sky sun intensity must be finite and between 0 and 10.");
        }
        if (!std::isfinite(sky.sunSizeDegrees) || sky.sunSizeDegrees < 0.05f || sky.sunSizeDegrees > 5.0f) {
            return Invalid("Sky sun size must be finite and between 0.05 and 5 degrees.");
        }
    }
    return {};
}

Result<void> ValidateFrameMatrices(const FrameMatrices& frame) {
    if (!AllFinite(frame.view)) {
        return Invalid("The view matrix contains a non-finite value.");
    }
    if (!AllFinite(frame.projection)) {
        return Invalid("The projection matrix contains a non-finite value.");
    }
    return {};
}

DirectX::XMFLOAT4X4 ComputeNormalMatrix(const DirectX::XMFLOAT4X4& world) noexcept {
    // a[r][c] is the upper-left 3x3 block; row r is the image of object axis r (row vectors).
    double a[3][3];
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            a[row][column] = world.m[row][column];
        }
    }

    // Cofactor matrix C (C[r][c] = (-1)^(r+c) * minor(r, c)). The inverse transpose of A is C / det(A)
    // because inverse(A) = transpose(C) / det(A).
    double cofactor[3][3];
    cofactor[0][0] = a[1][1] * a[2][2] - a[1][2] * a[2][1];
    cofactor[0][1] = a[1][2] * a[2][0] - a[1][0] * a[2][2];
    cofactor[0][2] = a[1][0] * a[2][1] - a[1][1] * a[2][0];
    cofactor[1][0] = a[0][2] * a[2][1] - a[0][1] * a[2][2];
    cofactor[1][1] = a[0][0] * a[2][2] - a[0][2] * a[2][0];
    cofactor[1][2] = a[0][1] * a[2][0] - a[0][0] * a[2][1];
    cofactor[2][0] = a[0][1] * a[1][2] - a[0][2] * a[1][1];
    cofactor[2][1] = a[0][2] * a[1][0] - a[0][0] * a[1][2];
    cofactor[2][2] = a[0][0] * a[1][1] - a[0][1] * a[1][0];
    const double determinant = a[0][0] * cofactor[0][0] + a[0][1] * cofactor[0][1] + a[0][2] * cofactor[0][2];

    // |det| <= product of the row lengths (Hadamard); a ratio near zero means the rows are
    // (numerically) linearly dependent, i.e. the transform flattens space and has no inverse.
    const double rowLength0 = std::sqrt(a[0][0] * a[0][0] + a[0][1] * a[0][1] + a[0][2] * a[0][2]);
    const double rowLength1 = std::sqrt(a[1][0] * a[1][0] + a[1][1] * a[1][1] + a[1][2] * a[1][2]);
    const double rowLength2 = std::sqrt(a[2][0] * a[2][0] + a[2][1] * a[2][1] + a[2][2] * a[2][2]);
    const double bound = rowLength0 * rowLength1 * rowLength2;

    DirectX::XMFLOAT4X4 result{};
    if (!std::isfinite(determinant) || !std::isfinite(bound) || !(bound > 0.0)
            || std::abs(determinant) <= bound * 1.0e-12) {
        return result; // all zero
    }
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            const double value = cofactor[row][column] / determinant;
            const float stored = static_cast<float>(value);
            if (!std::isfinite(stored)) {
                return DirectX::XMFLOAT4X4{};
            }
            result.m[row][column] = stored;
        }
    }
    result.m[3][3] = 1.0f;
    return result;
}

Result<DirectX::XMFLOAT3> CameraPositionFromView(const DirectX::XMFLOAT4X4& view) {
    if (!AllFinite(view)) {
        return Invalid("The view matrix contains a non-finite value.");
    }
    DirectX::XMVECTOR determinant = DirectX::XMVectorZero();
    const DirectX::XMMATRIX inverse = DirectX::XMMatrixInverse(&determinant, DirectX::XMLoadFloat4x4(&view));
    const float determinantValue = DirectX::XMVectorGetX(determinant);
    if (!std::isfinite(determinantValue) || determinantValue == 0.0f) {
        return Invalid("The view matrix is not invertible, so the camera position cannot be derived.");
    }
    DirectX::XMFLOAT4X4 stored{};
    DirectX::XMStoreFloat4x4(&stored, inverse);
    // For row vectors, the camera sits where view space has its origin: (0, 0, 0, 1) * inverse(view)
    // is the last row of the inverse.
    const float w = stored.m[3][3];
    if (!std::isfinite(w) || std::abs(w) < 1.0e-6f) {
        return Invalid("The view matrix is not an affine camera transform.");
    }
    const DirectX::XMFLOAT3 position{stored.m[3][0] / w, stored.m[3][1] / w, stored.m[3][2] / w};
    if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z)) {
        return Invalid("The view matrix is too badly conditioned to derive the camera position.");
    }
    return position;
}

Result<FrameConstants> BuildFrameConstants(const FrameLighting& lighting,
        const DirectX::XMFLOAT4X4& view) {
    if (auto valid = ValidateLighting(lighting); !valid) {
        return valid.GetError();
    }
    auto camera = CameraPositionFromView(view);
    if (!camera) {
        return camera.GetError();
    }

    FrameConstants constants{};
    constants.cameraPosition = camera.Value();
    constants.padding0 = lighting.timeSeconds;
    if (lighting.hemisphere.enabled) {
        const auto pack = [&](const DirectX::XMFLOAT3& color, float enabled) {
            return DirectX::XMFLOAT4{SrgbToLinear(color.x) * lighting.hemisphere.intensity,
                SrgbToLinear(color.y) * lighting.hemisphere.intensity,
                SrgbToLinear(color.z) * lighting.hemisphere.intensity, enabled};
        };
        constants.hemisphereSky = pack(lighting.hemisphere.skyColor, 1);
        constants.hemisphereGround = pack(lighting.hemisphere.groundColor, 0);
    }
    // The shadow fields stay zero ("no shadow map"); ApplyDirectionalShadow fills them from the projection.
    constants.ambientColor = {
        SrgbToLinear(lighting.ambientColor.x) * lighting.ambientIntensity,
        SrgbToLinear(lighting.ambientColor.y) * lighting.ambientIntensity,
        SrgbToLinear(lighting.ambientColor.z) * lighting.ambientIntensity};
    if (lighting.fog.enabled) {
        constants.fogColor = {SrgbToLinear(lighting.fog.color.x),
            SrgbToLinear(lighting.fog.color.y), SrgbToLinear(lighting.fog.color.z), 0.0f};
        constants.fogParams = {1.0f, lighting.fog.startDistance,
            1.0f / (lighting.fog.endDistance - lighting.fog.startDistance), 0.0f};
    }
    if (lighting.sky.enabled) {
        const auto& sky = lighting.sky;
        constants.skyHorizonColor = {SrgbToLinear(sky.horizonColor.x),
            SrgbToLinear(sky.horizonColor.y), SrgbToLinear(sky.horizonColor.z), 1.0f};
        constants.skyZenithColor = {SrgbToLinear(sky.zenithColor.x),
            SrgbToLinear(sky.zenithColor.y), SrgbToLinear(sky.zenithColor.z), 0.0f};
        constants.skySunColor = {SrgbToLinear(sky.sunColor.x) * sky.sunIntensity,
            SrgbToLinear(sky.sunColor.y) * sky.sunIntensity,
            SrgbToLinear(sky.sunColor.z) * sky.sunIntensity, 0.0f};
        constants.skySunDirection.w = std::cos(sky.sunSizeDegrees * DirectX::XM_PI / 180.0f);
    }
    for (std::uint32_t index = 0; index < lighting.directionalLightCount; ++index) {
        const DirectionalLight& light = lighting.directionalLights[index];
        const double length = LengthOf(light.direction);
        // The light travels along `direction`; shading needs the vector pointing back at the light.
        constants.lightDirection[index] = {
            static_cast<float>(-static_cast<double>(light.direction.x) / length),
            static_cast<float>(-static_cast<double>(light.direction.y) / length),
            static_cast<float>(-static_cast<double>(light.direction.z) / length), 0.0f};
        constants.lightColor[index] = {
            SrgbToLinear(light.color.x) * light.intensity,
            SrgbToLinear(light.color.y) * light.intensity,
            SrgbToLinear(light.color.z) * light.intensity, 0.0f};
    }
    if (lighting.sky.enabled && lighting.directionalLightCount > 0) {
        constants.skySunDirection.x = constants.lightDirection[0].x;
        constants.skySunDirection.y = constants.lightDirection[0].y;
        constants.skySunDirection.z = constants.lightDirection[0].z;
    }
    return constants;
}

Result<void> ApplySkyCamera(FrameConstants& constants, const FrameMatrices& frame) {
    using namespace DirectX;
    if (constants.skyHorizonColor.w < 0.5f) {
        return {};
    }
    if (auto valid = ValidateFrameMatrices(frame); !valid) {
        return valid;
    }
    const auto& projection = frame.projection;
    // Standard centered and off-center left-handed perspective cameras. The homogeneous
    // divisor is independent of X/Y, allowing a linear ray basis across the screen.
    if (!(projection._11 > 0.0f) || !(projection._22 > 0.0f)
            || std::abs(projection._34 - 1.0f) > 1.0e-6f
            || std::abs(projection._14) > 1.0e-6f || std::abs(projection._24) > 1.0e-6f
            || std::abs(projection._13) > 1.0e-6f || std::abs(projection._23) > 1.0e-6f
            || std::abs(projection._41) > 1.0e-6f || std::abs(projection._42) > 1.0e-6f
            || std::abs(projection._44) > 1.0e-6f) {
        return Invalid("Sky requires a left-handed perspective projection.");
    }
    XMVECTOR projectionDeterminant;
    const XMMATRIX inverseProjection = XMMatrixInverse(&projectionDeterminant, XMLoadFloat4x4(&projection));
    XMVECTOR viewDeterminant;
    const XMMATRIX inverseView = XMMatrixInverse(&viewDeterminant, XMLoadFloat4x4(&frame.view));
    if (!std::isfinite(XMVectorGetX(projectionDeterminant)) || XMVectorGetX(projectionDeterminant) == 0.0f
            || !std::isfinite(XMVectorGetX(viewDeterminant)) || XMVectorGetX(viewDeterminant) == 0.0f) {
        return Invalid("Sky camera matrices must be invertible.");
    }
    // Unproject the near clip plane (z = 0), then rotate its basis into the world. Using
    // TransformNormal intentionally removes translation: moving the player cannot move the sky.
    const auto ray = [&](float x, float y) {
        return XMVector3TransformNormal(XMVector3TransformCoord(XMVectorSet(x, y, 0.0f, 1.0f),
            inverseProjection), inverseView);
    };
    const XMVECTOR forward = ray(0.0f, 0.0f);
    const XMVECTOR right = ray(1.0f, 0.0f) - forward;
    const XMVECTOR up = ray(0.0f, 1.0f) - forward;
    XMFLOAT3 storedForward, storedRight, storedUp;
    XMStoreFloat3(&storedForward, forward);
    XMStoreFloat3(&storedRight, right);
    XMStoreFloat3(&storedUp, up);
    const double scale = std::max({LengthOf(storedForward), LengthOf(storedRight), LengthOf(storedUp)});
    if (!std::isfinite(scale) || !(scale > 0.0)
            || !(LengthOf(storedForward) / scale > 1.0e-6)
            || !(LengthOf(storedRight) / scale > 1.0e-6)
            || !(LengthOf(storedUp) / scale > 1.0e-6)) {
        return Invalid("Sky camera rays cannot be represented reliably.");
    }
    const auto packed = [scale](const XMFLOAT3& value) {
        return XMFLOAT4{static_cast<float>(value.x / scale), static_cast<float>(value.y / scale),
            static_cast<float>(value.z / scale), 0.0f};
    };
    constants.skyRayForward = packed(storedForward);
    constants.skyRayRight = packed(storedRight);
    constants.skyRayUp = packed(storedUp);
    return {};
}

} // namespace hollow
