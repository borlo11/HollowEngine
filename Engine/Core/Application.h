#pragma once

#include "Engine/Core/SdlContext.h"
#include "Engine/Core/Input.h"
#include "Engine/Core/Window.h"
#include "Engine/Renderer/D3D11Renderer.h"

#include <array>
#include <functional>

namespace hollow {

class Logger;

class Application {
public:
    Application(Logger& logger, const WindowConfig& windowConfig,
                std::array<float, 4> clearColor = {0.10f, 0.18f, 0.16f, 1.0f});

    // Geometry and transform are borrowed for the duration of Run.
    void Run(const std::function<void(double)>& update, const VertexBuffer* geometry = nullptr,
             const RenderTransform* transform = nullptr);
    [[nodiscard]] D3D11Renderer& Renderer() noexcept;
    [[nodiscard]] Input& InputState() noexcept;

private:
    // Destruction order: renderer, window, SDL. The logger outlives all three.
    Logger& logger_;
    SdlContext sdl_;
    Window window_;
    Input input_;
    D3D11Renderer renderer_;
    std::array<float, 4> clearColor_;
};

} // namespace hollow
