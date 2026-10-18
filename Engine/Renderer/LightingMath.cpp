#include "Engine/Renderer/LightingMath.h"

#include "Engine/Assets/MipChain.h"

#include <cmath>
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

Result<void> ValidateLighting(const FrameLighting& lighting) {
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
    constants.ambientColor = {
        SrgbToLinear(lighting.ambientColor.x) * lighting.ambientIntensity,
        SrgbToLinear(lighting.ambientColor.y) * lighting.ambientIntensity,
        SrgbToLinear(lighting.ambientColor.z) * lighting.ambientIntensity};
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
    return constants;
}

} // namespace hollow
