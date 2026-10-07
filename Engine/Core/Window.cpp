#include "Engine/Core/Window.h"

#include "Engine/Core/Logger.h"

#include <SDL3/SDL_error.h>

#include <stdexcept>
#include <string>

namespace hollow {

Window::Window(Logger& logger, const WindowConfig& config) : logger_(logger) {
    if (config.width <= 0 || config.height <= 0) {
        throw std::invalid_argument("Window dimensions must be positive.");
    }

    window_.reset(SDL_CreateWindow(
        config.title.c_str(), config.width, config.height, SDL_WINDOW_RESIZABLE));

    if (!window_) {
        throw std::runtime_error("Window creation failed: " + std::string(SDL_GetError()));
    }

    logger_.Info("Window created.");
}

Window::~Window() {
    window_.reset();
    logger_.Info("Window destroyed.");
}

SDL_WindowID Window::Id() const {
    return SDL_GetWindowID(window_.get());
}

SDL_Window* Window::Handle() const noexcept {
    return window_.get();
}

void Window::Deleter::operator()(SDL_Window* window) const noexcept {
    SDL_DestroyWindow(window);
}

} // namespace hollow
