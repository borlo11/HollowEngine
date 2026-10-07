#pragma once

#include <DirectXMath.h>

namespace hollow {

class Camera final {
public:
    Camera(DirectX::XMFLOAT3 position = {0.0f, 1.5f, -4.0f},
           float yawRadians = 0.0f, float pitchRadians = 0.0f);

    void Move(float forward, float right, float vertical, float deltaSeconds,
              float speed = 5.0f);
    void Look(float mouseDeltaX, float mouseDeltaY, float sensitivity = 0.0025f);

    [[nodiscard]] DirectX::XMMATRIX View() const noexcept;
    [[nodiscard]] const DirectX::XMFLOAT3& Position() const noexcept;
    [[nodiscard]] float Yaw() const noexcept;
    [[nodiscard]] float Pitch() const noexcept;

private:
    DirectX::XMFLOAT3 position_;
    float yawRadians_;
    float pitchRadians_;
};

} // namespace hollow
