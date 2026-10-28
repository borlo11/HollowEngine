#include "Engine/Core/Application.h"
#include "Engine/Core/Logger.h"
#include "Engine/Core/Version.h"
#include "Engine/Assets/AssetLocator.h"
#if defined(HOLLOW_ASH_VALLEY_GAME)
#include "Game/AshValleyGame.h"
#else
#include "Game/HollowGame.h"
#endif

#include <SDL3/SDL_main.h>

#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>
#include <fstream>
#include <sstream>
#include <filesystem>

namespace {

struct CommandLine {
    bool smokeTest = false;
    int frames = 0;
    bool exportAssets = false;
    std::string quality="high";
    std::string lighting="golden";
};

CommandLine ParseCommandLine(int argc, char* argv[]) {
    CommandLine result;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--smoke-test") {
            result.smokeTest = true;
        } else if (argument == "--export-assets") {
            result.exportAssets = true;
        } else if (argument == "--frames" && i + 1 < argc) {
            result.frames = std::stoi(argv[++i]);
            if (result.frames < 1) {
                throw std::invalid_argument("--frames must be positive");
            }
        } else if (argument=="--quality" && i+1<argc) {
            result.quality=argv[++i];
            if (result.quality!="low" && result.quality!="medium" && result.quality!="high")
                throw std::invalid_argument("--quality expects low, medium or high");
        } else if (argument=="--lighting" && i+1<argc) {
            result.lighting=argv[++i];
            if (result.lighting!="day" && result.lighting!="golden")
                throw std::invalid_argument("--lighting expects day or golden");
        } else {
            throw std::invalid_argument("Unknown command-line argument: " + argument);
        }
    }
    return result;
}

hollow::RuntimeConfig LoadRuntimeConfig(hollow::Logger& logger) {
    hollow::RuntimeConfig config;
#if defined(HOLLOW_ASH_VALLEY_GAME)
    config.width=1920;
    config.height=1080;
    config.clearColor = {0.30f, 0.38f, 0.43f, 1.0f};
#endif
    const auto directory = hollow::ExecutableDirectory();
    if (!directory) throw std::runtime_error(directory.GetError().Describe());
    std::ifstream file(directory.Value() / "runtime.cfg", std::ios::binary);
    if (!file) {
        logger.Info("No runtime.cfg found; using default runtime settings.");
        return config;
    }
    std::ostringstream contents;
    contents << file.rdbuf();
    const auto parsed = hollow::RuntimeConfigParser::Parse(contents.str());
    if (!parsed) {
        throw std::runtime_error("runtime.cfg rejected: " + parsed.GetError().Describe());
    }
    logger.Info("Loaded runtime.cfg.");
    return parsed.Value();
}

}

int main(int argc, char* argv[]) {
    hollow::Logger logger(std::clog);
    logger.Info("Starting " + std::string(hollow::kEngineName) + " " + std::string(hollow::kEngineVersion));

    try {
        const CommandLine commandLine = ParseCommandLine(argc, argv);
        {
            const hollow::RuntimeConfig runtimeConfig = LoadRuntimeConfig(logger);
            hollow::Application application(logger, runtimeConfig);
#if defined(HOLLOW_ASH_VALLEY_GAME)
            const auto directory = hollow::ExecutableDirectory();
            if (!directory) throw std::runtime_error(directory.GetError().Describe());
            const auto quality=commandLine.quality=="low"?hollow::game::VisualQuality::Low:
                commandLine.quality=="medium"?hollow::game::VisualQuality::Medium:hollow::game::VisualQuality::High;
            const auto lighting=commandLine.lighting=="day"?hollow::game::LightingPreset::Daylight:hollow::game::LightingPreset::GoldenHour;
            hollow::game::AshValleyGame game(logger, application, directory.Value() / "Saves" / "quicksave.avs",quality,lighting);
#else
            hollow::game::HollowGame game(logger, application.Renderer(), application.InputState(),
                                          application.Assets());
#endif
            if (commandLine.exportAssets) {
                logger.Info("Asset export requested; shipped Assets directory is already available beside the executable.");
            }
            if (commandLine.smokeTest || commandLine.frames > 0) {
                const int requestedFrames = commandLine.frames > 0 ? commandLine.frames : 1;
                for (int frame = 0; frame < requestedFrames; ++frame) {
                    game.Update(1.0 / 60.0);
                    const hollow::FrameView view = game.PrepareFrame();
                    const bool rendered = application.Renderer().RenderFrame(
                        runtimeConfig.clearColor, view.items,
                        view.frame ? *view.frame : hollow::FrameMatrices{},
                        view.lighting ? *view.lighting : hollow::FrameLighting{});
                    if (!rendered) throw std::runtime_error("Smoke test could not render a frame.");
                }
            } else {
                application.Run([&game](double deltaSeconds) { game.Update(deltaSeconds); },
                                [&game] { return game.PrepareFrame(); });
            }
        }
        logger.Info(std::string(hollow::kEngineName) + " " + std::string(hollow::kEngineVersion)
                    + " stopped successfully");
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        logger.Error(std::string("Hollow Engine startup/runtime failure: ") + error.what());
        return EXIT_FAILURE;
    }
}
