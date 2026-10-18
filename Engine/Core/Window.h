#pragma once

#include "Engine/Core/Version.h"

#include <SDL3/SDL_video.h>

#include <memory>
#include <string>

namespace hollow {

class Logger;

struct WindowConfig {
    std::string title = std::string(kEngineName) + " " + std::string(kEngineVersion);
    int width = 1280;
    int height = 720;
};

class Window {
public:
    Window(Logger& logger, const WindowConfig& config);
    ~Window();

    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;
    Window(Window&&) = delete;
    Window& operator=(Window&&) = delete;

    [[nodiscard]] SDL_WindowID Id() const;
    // Borrowed handle; ownership remains with this Window.
    [[nodiscard]] SDL_Window* Handle() const noexcept;

private:
    struct Deleter {
        void operator()(SDL_Window* window) const noexcept;
    };

    Logger& logger_;
    std::unique_ptr<SDL_Window, Deleter> window_;
};

} // namespace hollow
