#pragma once

#include "Engine/Assets/AssetManager.h"
#include "Engine/Core/SdlContext.h"
#include "Engine/Core/Input.h"
#include "Engine/Core/Window.h"
#include "Engine/Renderer/D3D11Renderer.h"

#include <array>
#include <functional>
#include <span>

namespace hollow {

class Logger;

class Application {
public:
    Application(Logger& logger, const WindowConfig& windowConfig,
                std::array<float, 4> clearColor = {0.10f, 0.18f, 0.16f, 1.0f});

    // Items, frame matrices and lighting are borrowed for the duration of Run and read again every
    // frame, after `update` returned. Without lighting the scene is drawn unlit (colors exactly as
    // authored).
    void Run(const std::function<void(double)>& update,
             std::span<const RenderItem> items = {}, const FrameMatrices* frame = nullptr,
             const FrameLighting* lighting = nullptr);
    [[nodiscard]] D3D11Renderer& Renderer() noexcept;
    [[nodiscard]] Input& InputState() noexcept;
    [[nodiscard]] AssetManager& Assets() noexcept;

private:
    // Destruction order: assets, renderer, window, SDL. The logger outlives all of them.
    Logger& logger_;
    SdlContext sdl_;
    Window window_;
    Input input_;
    D3D11Renderer renderer_;
    AssetManager assets_;
    std::array<float, 4> clearColor_;
};

} // namespace hollow
