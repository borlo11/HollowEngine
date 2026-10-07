#include "Game/HollowGame.h"
#include "Game/SceneGeometry.h"

#include "Engine/Core/Logger.h"
#include <SDL3/SDL_scancode.h>
#include "Engine/Renderer/D3D11Renderer.h"

#include <cmath>
#include <iomanip>
#include <numbers>
#include <sstream>

namespace hollow::game {
HollowGame::HollowGame(Logger& logger, D3D11Renderer& renderer, Input& input)
    : logger_(logger), renderer_(renderer), input_(input),
      scene_(renderer.CreateVertexBuffer(SceneVertices)) {
    UpdateTransform();
}

const VertexBuffer& HollowGame::Scene() const noexcept {
    return scene_;
}

const RenderTransform& HollowGame::Transform() const noexcept {
    return transform_;
}

void HollowGame::UpdateTransform() {
    using namespace DirectX;

    const float angle = static_cast<float>(rotationRadians_);
    const XMMATRIX world = XMMatrixRotationX(angle * 0.5f) * XMMatrixRotationY(angle);
    const XMMATRIX view = camera_.View();
    const XMMATRIX projection = XMMatrixPerspectiveFovLH(XM_PI / 3.0f,
                                                        renderer_.AspectRatio(), 0.1f, 100.0f);
    // HLSL uses row_major and mul(position, worldViewProjection).
    XMStoreFloat4x4(&transform_.worldViewProjection, world * view * projection);
}

void HollowGame::Update(double deltaSeconds) {
    const float forward = (input_.IsKeyDown(SDL_SCANCODE_W) ? 1.0f : 0.0f)
        - (input_.IsKeyDown(SDL_SCANCODE_S) ? 1.0f : 0.0f);
    const float right = (input_.IsKeyDown(SDL_SCANCODE_D) ? 1.0f : 0.0f)
        - (input_.IsKeyDown(SDL_SCANCODE_A) ? 1.0f : 0.0f);
    const float vertical = (input_.IsKeyDown(SDL_SCANCODE_SPACE) ? 1.0f : 0.0f)
        - (input_.IsKeyDown(SDL_SCANCODE_LCTRL) ? 1.0f : 0.0f);
    camera_.Look(input_.MouseDeltaX(), input_.MouseDeltaY());
    camera_.Move(forward, right, vertical, static_cast<float>(deltaSeconds));
    UpdateTransform();

    // Both rotations repeat after 4 pi, so wrapping keeps motion continuous.
    rotationRadians_ = std::fmod(rotationRadians_ + deltaSeconds * 0.7,
                                 4.0 * std::numbers::pi);

    sampleSeconds_ += deltaSeconds;
    ++sampleFrames_;

    if (sampleSeconds_ >= 1.0) {
        std::ostringstream message;
        message << std::fixed << std::setprecision(2)
                << "Game update: " << static_cast<double>(sampleFrames_) / sampleSeconds_
                << " updates/s, delta time " << deltaSeconds * 1000.0 << " ms";
        logger_.Info(message.str());
        sampleSeconds_ = 0.0;
        sampleFrames_ = 0;
    }
}

}
