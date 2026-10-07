#pragma once

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_video.h>

namespace hollow {

class Logger;

class Input final {
public:
    Input(Logger& logger, SDL_Window* window);
    ~Input() noexcept;

    Input(const Input&) = delete;
    Input& operator=(const Input&) = delete;

    void HandleEvent(const SDL_Event& event);
    void Update();
    [[nodiscard]] bool IsKeyDown(SDL_Scancode key) const noexcept;
    [[nodiscard]] float MouseDeltaX() const noexcept;
    [[nodiscard]] float MouseDeltaY() const noexcept;
    [[nodiscard]] bool RelativeMouseModeActive() const noexcept;

private:
    Logger& logger_;
    SDL_Window* window_;
    const bool* keyboardState_ = nullptr;
    int keyboardCount_ = 0;
    float mouseDeltaX_ = 0.0f;
    float mouseDeltaY_ = 0.0f;
    bool relativeMode_ = false;
    bool focused_ = true;
    bool discardNextMouseDelta_ = false;
};

} // namespace hollow
