#pragma once

#include "Engine/Assets/AssetManager.h"
#include "Engine/Core/SdlContext.h"
#include "Engine/Core/RuntimeConfig.h"
#include "Engine/Core/Input.h"
#include "Engine/Core/Window.h"
#include "Engine/Renderer/D3D11Renderer.h"

#include <array>
#include <functional>
#include <span>
#include <cstdint>

namespace hollow {

class Logger;

// What the application draws in one frame. Every member is borrowed: it only has to stay valid
// until the next call of the game's callbacks, because the application reads it right away. A null
// `frame` means identity matrices; a null `lighting` draws the scene unlit (colors exactly as
// authored).
struct FrameView {
    std::span<const RenderItem> items;
    const FrameMatrices* frame = nullptr;
    const FrameLighting* lighting = nullptr;
};

class Application {
public:
    Application(Logger& logger, const WindowConfig& windowConfig,
                 std::array<float, 4> clearColor = {0.10f, 0.18f, 0.16f, 1.0f});
    Application(Logger& logger, const RuntimeConfig& config);

    // Fixed list: items, frame matrices and lighting are borrowed for the duration of Run and read
    // again every frame, after `update` returned. The items span must therefore never dangle - a
    // container that can reallocate is not compatible with this overload; use the one below.
    void Run(const std::function<void(double)>& update,
             std::span<const RenderItem> items = {}, const FrameMatrices* frame = nullptr,
             const FrameLighting* lighting = nullptr);

    // Per-frame contract. Each frame, on the main thread and in this order:
    //   1. window events and input are collected;
    //   2. update(deltaSeconds) advances the game (scene, physics, camera);
    //   3. prepare() returns the data to draw (typically Scene::BuildRenderItems plus the frame
    //      matrices and lighting) - the view is read again every frame, so the game may rebuild or
    //      reallocate its render list between frames;
    //   4. the renderer draws and presents.
    // Both callbacks must be callable (std::invalid_argument otherwise); an exception thrown by
    // either ends the loop and propagates out of Run.
    void Run(const std::function<void(double)>& update, const std::function<FrameView()>& prepare);
    [[nodiscard]] D3D11Renderer& Renderer() noexcept;
    [[nodiscard]] Input& InputState() noexcept;
    [[nodiscard]] AssetManager& Assets() noexcept;
    void SetWindowTitle(const std::string& title);
    [[nodiscard]] std::uint64_t FrameCount() const noexcept { return frameCount_; }
    void RequestQuit() noexcept { quitRequested_ = true; }
    [[nodiscard]] bool QuitRequested() const noexcept { return quitRequested_; }

private:
    // Prepare is never empty here.
    void RunLoop(const std::function<void(double)>& update, const std::function<FrameView()>& prepare);

    // Destruction order: assets, renderer, window, SDL. The logger outlives all of them.
    Logger& logger_;
    SdlContext sdl_;
    Window window_;
    Input input_;
    D3D11Renderer renderer_;
    AssetManager assets_;
    std::array<float, 4> clearColor_;
    bool quitRequested_ = false;
    std::uint64_t frameCount_ = 0;
};

} // namespace hollow
