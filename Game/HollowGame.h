#pragma once

#include "Engine/Renderer/VertexBuffer.h"
#include "Engine/Renderer/RenderTransform.h"
#include "Engine/Core/Input.h"
#include "Engine/World/Camera.h"

#include <cstdint>

namespace hollow {
class Logger;
class D3D11Renderer;
}

namespace hollow::game {

class HollowGame final {
public:
    HollowGame(Logger& logger, D3D11Renderer& renderer, Input& input);
    void Update(double deltaSeconds);
    [[nodiscard]] const VertexBuffer& Scene() const noexcept;
    [[nodiscard]] const RenderTransform& Transform() const noexcept;

private:
    void UpdateTransform();

    Logger& logger_;
    D3D11Renderer& renderer_;
    Input& input_;
    Camera camera_;
    VertexBuffer scene_;
    RenderTransform transform_;
    double rotationRadians_ = 0.35;
    double sampleSeconds_ = 0.0;
    std::uint64_t sampleFrames_ = 0;
};

}
