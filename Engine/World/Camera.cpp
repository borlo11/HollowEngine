#include "Engine/World/Camera.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hollow {

Camera::Camera(DirectX::XMFLOAT3 position, float yawRadians, float pitchRadians)
    : position_(position), yawRadians_(yawRadians), pitchRadians_(pitchRadians) {
    Look(0.0f, 0.0f);
}

void Camera::Move(float forward, float right, float vertical, float deltaSeconds, float speed) {
    using namespace DirectX;
    const float distance = speed * std::max(0.0f, static_cast<float>(deltaSeconds));
    const float sinYaw = std::sin(yawRadians_);
    const float cosYaw = std::cos(yawRadians_);
    position_.x += (sinYaw * forward + cosYaw * right) * distance;
    position_.z += (cosYaw * forward - sinYaw * right) * distance;
    position_.y += vertical * distance;
}

void Camera::Look(float mouseDeltaX, float mouseDeltaY, float sensitivity) {
    yawRadians_ += mouseDeltaX * sensitivity;
    pitchRadians_ += mouseDeltaY * sensitivity;
    constexpr float limit = std::numbers::pi_v<float> * 0.49f;
    pitchRadians_ = std::clamp(pitchRadians_, -limit, limit);
}

DirectX::XMMATRIX Camera::View() const noexcept {
    using namespace DirectX;
    const XMVECTOR position = XMLoadFloat3(&position_);
    const XMVECTOR forward = XMVectorSet(
        std::sin(yawRadians_) * std::cos(pitchRadians_),
        std::sin(pitchRadians_),
        std::cos(yawRadians_) * std::cos(pitchRadians_), 0.0f);
    return XMMatrixLookToLH(position, forward, XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f));
}

const DirectX::XMFLOAT3& Camera::Position() const noexcept { return position_; }
float Camera::Yaw() const noexcept { return yawRadians_; }
float Camera::Pitch() const noexcept { return pitchRadians_; }

} // namespace hollow
