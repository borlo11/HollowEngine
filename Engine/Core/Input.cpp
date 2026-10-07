#include "Engine/Core/Input.h"

#include "Engine/Core/Logger.h"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_events.h>

#include <stdexcept>
#include <string>

namespace hollow {

Input::Input(Logger& logger, SDL_Window* window) : logger_(logger), window_(window) {
    if (!window_) {
        throw std::invalid_argument("Input requires an SDL window.");
    }
    relativeMode_ = SDL_SetWindowRelativeMouseMode(window_, true);
    if (!relativeMode_) {
        logger_.Info("Relative mouse mode unavailable: " + std::string(SDL_GetError()));
    }
}

Input::~Input() noexcept {
    if (window_ && relativeMode_) {
        SDL_SetWindowRelativeMouseMode(window_, false);
    }
}

void Input::Update() {
    SDL_PumpEvents();
    keyboardState_ = SDL_GetKeyboardState(&keyboardCount_);
    mouseDeltaX_ = 0.0f;
    mouseDeltaY_ = 0.0f;
    if (relativeMode_) {
        SDL_GetRelativeMouseState(&mouseDeltaX_, &mouseDeltaY_);
    }
}

bool Input::IsKeyDown(SDL_Scancode key) const noexcept {
    return keyboardState_ && key >= 0 && key < keyboardCount_ && keyboardState_[key];
}

float Input::MouseDeltaX() const noexcept { return mouseDeltaX_; }
float Input::MouseDeltaY() const noexcept { return mouseDeltaY_; }

} // namespace hollow
