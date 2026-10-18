#include "Engine/Core/Application.h"
#include "Engine/Core/Logger.h"
#include "Engine/Core/Version.h"
#include "Game/HollowGame.h"

#include <SDL3/SDL_main.h>

#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>

int main(int, char*[]) {
    hollow::Logger logger(std::clog);
    logger.Info("Starting " + std::string(hollow::kEngineName) + " " + std::string(hollow::kEngineVersion));

    try {
        {
            hollow::Application application(logger, hollow::WindowConfig{});
            hollow::game::HollowGame game(logger, application.Renderer(), application.InputState(),
                                          application.Assets());
            application.Run([&game](double deltaSeconds) { game.Update(deltaSeconds); },
                            game.RenderItems(), &game.Frame(), &game.Lighting());
        }
        logger.Info(std::string(hollow::kEngineName) + " " + std::string(hollow::kEngineVersion)
                    + " stopped successfully");
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        logger.Error(std::string("Hollow Engine startup/runtime failure: ") + error.what());
        return EXIT_FAILURE;
    }
}
