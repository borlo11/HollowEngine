#include "Engine/Core/Application.h"
#include "Engine/Core/Logger.h"
#include "Game/HollowGame.h"

#include <SDL3/SDL_main.h>

#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>

int main(int, char*[]) {
    hollow::Logger logger(std::clog);
    logger.Info("Starting Hollow Engine 0.06");

    try {
        {
            hollow::Application application(logger, hollow::WindowConfig{});
            hollow::game::HollowGame game(logger, application.Renderer(), application.InputState());
            application.Run([&game](double deltaSeconds) { game.Update(deltaSeconds); },
                            game.RenderItems(), &game.Frame());
        }
        logger.Info("Hollow Engine 0.06 stopped successfully");
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        logger.Error(std::string("Hollow Engine startup/runtime failure: ") + error.what());
        return EXIT_FAILURE;
    }
}
