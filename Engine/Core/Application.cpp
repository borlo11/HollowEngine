#include "Engine/Core/Application.h"

#include "Engine/Assets/AssetLocator.h"
#include "Engine/Core/FrameClock.h"
#include "Engine/Core/Logger.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_timer.h>

#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace hollow {
namespace {

// A missing asset folder is reported but not fatal: the engine still starts and every texture
// request then falls back to the visible "missing texture" image.
std::optional<AssetResolver> LocateAssets(Logger& logger) {
    auto located = LocateAssetRoot();
    if (!located) {
        logger.Error("Asset root unavailable: " + located.GetError().Describe());
        return std::nullopt;
    }
    logger.Info("Asset root: " + PathToUtf8(located.Value().Root()));
    return std::move(located).Value();
}

} // namespace

Application::Application(Logger& logger, const WindowConfig& windowConfig,
                         std::array<float, 4> clearColor)
    : logger_(logger), sdl_(logger), window_(logger, windowConfig),
      input_(logger, window_.Handle()), renderer_(logger, window_.Handle(), true),
      assets_(logger, renderer_, LocateAssets(logger)), clearColor_(clearColor) {}

Application::Application(Logger& logger, const RuntimeConfig& config)
    : logger_(logger), sdl_(logger),
      window_(logger, WindowConfig{std::string(kEngineName) + " " + std::string(kEngineVersion), config.width, config.height}),
      input_(logger, window_.Handle()), renderer_(logger, window_.Handle(), config.vsync),
      assets_(logger, renderer_, LocateAssets(logger)), clearColor_(config.clearColor) {}

void Application::Run(const std::function<void(double)>& update,
                      std::span<const RenderItem> items, const FrameMatrices* frame,
                      const FrameLighting* lighting) {
    if (!update) {
        throw std::invalid_argument("The game update callback must be callable.");
    }
    RunLoop(update, [items, frame, lighting] { return FrameView{items, frame, lighting}; });
}

void Application::Run(const std::function<void(double)>& update,
                      const std::function<FrameView()>& prepare) {
    if (!update) {
        throw std::invalid_argument("The game update callback must be callable.");
    }
    if (!prepare) {
        throw std::invalid_argument("The frame preparation callback must be callable.");
    }
    RunLoop(update, prepare);
}

void Application::RunLoop(const std::function<void(double)>& update,
                          const std::function<FrameView()>& prepare) {
    const SDL_WindowID windowId = window_.Id();
    logger_.Info("Game loop started. Press Escape or close the window to exit.");

    FrameClock clock;
    clock.Reset();
    const FrameMatrices identityFrame;
    const FrameLighting unlit;
    bool running = true;
    quitRequested_ = false;
    frameCount_ = 0;
    while (running && !quitRequested_) {
        const double deltaTime = clock.Tick();

        SDL_Event event{};
        while (SDL_PollEvent(&event)) {
            input_.HandleEvent(event);
            if (event.type == SDL_EVENT_QUIT ||
                (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
                 event.window.windowID == windowId) ||
                (event.type == SDL_EVENT_KEY_DOWN && event.key.windowID == windowId &&
                 event.key.key == SDLK_ESCAPE && !event.key.repeat)) {
                running = false;
            }
        }

        if (!running) {
            break;
        }

        input_.Update();
        ++frameCount_;
        static_cast<void>(assets_.PollHotReload());
        update(deltaTime);
        const FrameView view = prepare();

        // Present supplies VSync pacing; skipped frames still yield the CPU.
        if (!renderer_.RenderFrame(clearColor_, view.items, view.frame ? *view.frame : identityFrame,
                view.lighting ? *view.lighting : unlit)) {
            SDL_Delay(16);
        }
    }

    logger_.Info("Game loop stopped.");
}

D3D11Renderer& Application::Renderer() noexcept {
    return renderer_;
}

Input& Application::InputState() noexcept {
    return input_;
}

AssetManager& Application::Assets() noexcept {
    return assets_;
}

void Application::SetWindowTitle(const std::string& title) {
    if (!SDL_SetWindowTitle(window_.Handle(), title.c_str())) {
        logger_.Warning(std::string("Could not update window title: ") + SDL_GetError());
    }
}

} // namespace hollow
