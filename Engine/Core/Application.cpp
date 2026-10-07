#include "Engine/Core/Application.h"

#include "Engine/Core/FrameClock.h"
#include "Engine/Core/Logger.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_timer.h>

#include <stdexcept>

namespace hollow {

Application::Application(Logger& logger, const WindowConfig& windowConfig,
                         std::array<float, 4> clearColor)
    : logger_(logger), sdl_(logger), window_(logger, windowConfig),
      input_(logger, window_.Handle()), renderer_(logger, window_.Handle()),
      clearColor_(clearColor) {}

void Application::Run(const std::function<void(double)>& update, const VertexBuffer* geometry,
                      const RenderTransform* transform) {
    if (!update) {
        throw std::invalid_argument("The game update callback must be callable.");
    }

    const SDL_WindowID windowId = window_.Id();
    logger_.Info("Game loop started. Press Escape or close the window to exit.");

    FrameClock clock;
    clock.Reset();
    const RenderTransform identityTransform;
    bool running = true;
    while (running) {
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
        update(deltaTime);

        // Present supplies VSync pacing; skipped frames still yield the CPU.
        if (!renderer_.RenderFrame(clearColor_, geometry,
                                   transform ? *transform : identityTransform)) {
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

} // namespace hollow
