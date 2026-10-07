#include "Engine/Core/SdlContext.h"

#include "Engine/Core/Logger.h"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_init.h>

#include <stdexcept>
#include <string>

namespace hollow {

SdlContext::SdlContext(Logger& logger) : logger_(logger) {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        const std::string error = SDL_GetError();
        SDL_Quit();
        throw std::runtime_error("SDL initialization failed: " + error);
    }

    logger_.Info("SDL video initialized.");
}

SdlContext::~SdlContext() {
    SDL_Quit();
    logger_.Info("SDL shut down.");
}

} // namespace hollow
