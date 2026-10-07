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
    const bool enabled = SDL_SetWindowRelativeMouseMode(window_, true);
    if (!enabled) {
        logger_.Error("Could not enable relative mouse mode: " + std::string(SDL_GetError()));
    }
    relativeMode_ = SDL_GetWindowRelativeMouseMode(window_);
    if (relativeMode_ != enabled) {
        logger_.Error("Relative mouse mode enable result does not match the effective state.");
    }
}

Input::~Input() noexcept {
    if (window_ && SDL_GetWindowRelativeMouseMode(window_)) {
        const bool disabled = SDL_SetWindowRelativeMouseMode(window_, false);
        if (!disabled) {
            logger_.Error("Could not disable relative mouse mode during input shutdown: "
                + std::string(SDL_GetError()));
        }
        relativeMode_ = SDL_GetWindowRelativeMouseMode(window_);
        if (relativeMode_) {
            logger_.Error("Relative mouse mode remained active during input shutdown.");
        }
    }
}

void Input::HandleEvent(const SDL_Event& event) {
    if (event.type != SDL_EVENT_WINDOW_FOCUS_LOST &&
        event.type != SDL_EVENT_WINDOW_FOCUS_GAINED) {
        return;
    }
    if (event.window.windowID != SDL_GetWindowID(window_)) {
        return;
    }

    if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        focused_ = false;
        mouseDeltaX_ = 0.0f;
        mouseDeltaY_ = 0.0f;
        discardNextMouseDelta_ = true;
        if (relativeMode_) {
            const bool disabled = SDL_SetWindowRelativeMouseMode(window_, false);
            if (!disabled) {
                logger_.Error("Could not disable relative mouse mode after focus loss: "
                    + std::string(SDL_GetError()));
            }
            relativeMode_ = SDL_GetWindowRelativeMouseMode(window_);
            if (relativeMode_) {
                logger_.Error("Relative mouse mode remained active after focus loss.");
            }
        }
    } else {
        focused_ = true;
        if (!relativeMode_) {
            const bool enabled = SDL_SetWindowRelativeMouseMode(window_, true);
            if (!enabled) {
                logger_.Error("Could not enable relative mouse mode after focus regain: "
                    + std::string(SDL_GetError()));
            }
            relativeMode_ = SDL_GetWindowRelativeMouseMode(window_);
            if (relativeMode_ != enabled) {
                logger_.Error("Relative mouse mode regain result does not match the effective state.");
            }
        }
        discardNextMouseDelta_ = true;
    }
}

void Input::Update() {
    SDL_PumpEvents();
    if ((SDL_GetWindowFlags(window_) & SDL_WINDOW_INPUT_FOCUS) == 0) {
        focused_ = false;
        mouseDeltaX_ = 0.0f;
        mouseDeltaY_ = 0.0f;
    }
    keyboardState_ = SDL_GetKeyboardState(&keyboardCount_);
    mouseDeltaX_ = 0.0f;
    mouseDeltaY_ = 0.0f;
    if (focused_ && relativeMode_) {
        SDL_GetRelativeMouseState(&mouseDeltaX_, &mouseDeltaY_);
        if (discardNextMouseDelta_) {
            mouseDeltaX_ = 0.0f;
            mouseDeltaY_ = 0.0f;
            discardNextMouseDelta_ = false;
        }
    }
}

bool Input::IsKeyDown(SDL_Scancode key) const noexcept {
    return focused_ && keyboardState_ && key >= 0 && key < keyboardCount_ && keyboardState_[key];
}

float Input::MouseDeltaX() const noexcept { return mouseDeltaX_; }
float Input::MouseDeltaY() const noexcept { return mouseDeltaY_; }
bool Input::RelativeMouseModeActive() const noexcept { return relativeMode_; }

} // namespace hollow
