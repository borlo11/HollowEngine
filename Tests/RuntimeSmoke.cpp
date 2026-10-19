#include "Engine/Core/Application.h"
#include "Engine/Core/Logger.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <cstdlib>
#include <exception>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void Require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

SDL_WindowID CurrentWindowId() {
    int count = 0;
    SDL_Window** windows = SDL_GetWindows(&count);
    const SDL_WindowID id = (windows && count == 1) ? SDL_GetWindowID(windows[0]) : 0;
    SDL_free(windows);
    Require(id != 0, "Expected exactly one live SDL window.");
    return id;
}

void Push(SDL_Event event) {
    Require(SDL_PushEvent(&event), "Could not queue an SDL event.");
}

void CheckExit(hollow::Logger& logger, Uint32 eventType, bool checkLongFrame) {
    int updates = 0;
    {
        hollow::Application application(logger, hollow::WindowConfig{});
        const SDL_WindowID id = CurrentWindowId();

        application.Run([&](double deltaSeconds) {
            Require(deltaSeconds >= 0.0, "Delta time must be nonnegative.");
            ++updates;
            if (updates == 2) {
                Require(deltaSeconds > 0.0, "Delta time must advance between updates.");
                if (checkLongFrame) {
                    SDL_Delay(275);
                }
            }
            if (updates == 3) {
                if (checkLongFrame) {
                    Require(deltaSeconds >= 0.250, "Delta time must preserve a slow frame.");
                }
                SDL_Event event{};
                event.type = eventType;
                if (eventType == SDL_EVENT_KEY_DOWN) {
                    event.key.windowID = id;
                    event.key.key = SDLK_ESCAPE;
                    event.key.repeat = false;
                } else if (eventType == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                    event.window.windowID = id;
                }
                Push(event);
            }
            Require(updates <= 3, "Game updated after a quit event.");
        });
    }
    Require(updates == 3, "Unexpected number of game updates.");
    Require(SDL_WasInit(0) == 0, "SDL subsystems leaked after shutdown.");
}

void CheckIgnoredKeys(hollow::Logger& logger) {
    int updates = 0;
    {
        hollow::Application application(logger, hollow::WindowConfig{});
        const SDL_WindowID id = CurrentWindowId();
        application.Run([&](double) {
            ++updates;
            if (updates == 1) {
                SDL_Event event{};
                event.type = SDL_EVENT_KEY_DOWN;
                event.key.windowID = id;
                event.key.key = SDLK_ESCAPE;
                event.key.repeat = true;
                Push(event);
                event.key.repeat = false;
                event.key.windowID = id + 1;
                Push(event);
                event.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
                event.window.windowID = id + 1;
                Push(event);
            } else if (updates == 2) {
                SDL_Event event{};
                event.type = SDL_EVENT_QUIT;
                Push(event);
            }
            Require(updates <= 2, "Quit event did not stop the loop.");
        });
    }
    Require(updates == 2, "Repeated Escape or an unrelated window event closed the app.");
    Require(SDL_WasInit(0) == 0, "SDL subsystems leaked after ignored-event check.");
}

void CheckFailures(hollow::Logger& logger) {
    bool failed = false;
    try {
        hollow::WindowConfig config;
        config.width = 0;
        hollow::Application application(logger, config);
    } catch (const std::invalid_argument&) {
        failed = true;
    }
    Require(failed, "Invalid window dimensions were accepted.");
    Require(SDL_WasInit(0) == 0, "SDL leaked during constructor failure.");

    failed = false;
    Require(SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "hollow-invalid-driver"),
            "Could not set the video failure test hint.");
    try {
        hollow::Application application(logger, hollow::WindowConfig{});
    } catch (const std::runtime_error&) {
        failed = true;
    }
    SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
    Require(failed, "An unavailable video driver did not fail initialization.");
    Require(SDL_WasInit(0) == 0, "SDL leaked after initialization failure.");

    {
        hollow::Application application(logger, hollow::WindowConfig{});
        failed = false;
        try {
            application.Run({});
        } catch (const std::invalid_argument&) {
            failed = true;
        }
        Require(failed, "An empty update callback was accepted.");

        failed = false;
        try {
            application.Run([](double) { throw std::runtime_error("Test game failure"); });
        } catch (const std::runtime_error& error) {
            failed = std::string(error.what()) == "Test game failure";
        }
        Require(failed, "The game's exception was not propagated.");
    }
    Require(SDL_WasInit(0) == 0, "SDL leaked after game failure.");
}


// 0.11 per-frame contract: events, then update, then prepare (which supplies what is drawn), then
// the draw - every frame, with the prepared data read fresh each time.
void CheckFrameContract(hollow::Logger& logger) {
    std::vector<std::string> calls;
    int updates = 0;
    {
        hollow::Application application(logger, hollow::WindowConfig{});
        const SDL_WindowID id = CurrentWindowId();
        // A render list whose storage is released and replaced every frame, like a scene that grows
        // and shrinks. If the application held on to the span of an earlier frame it would read
        // freed memory here (the debug heap and sanitizers catch that).
        std::vector<hollow::RenderItem> list;
        hollow::FrameMatrices matrices;
        hollow::FrameLighting lighting;
        application.Run(
            [&](double) {
                ++updates;
                calls.push_back("update");
                std::vector<hollow::RenderItem>().swap(list);
                list.reserve(static_cast<std::size_t>(updates) + 4);
                if (updates == 3) {
                    SDL_Event event{};
                    event.type = SDL_EVENT_KEY_DOWN;
                    event.key.windowID = id;
                    event.key.key = SDLK_ESCAPE;
                    event.key.repeat = false;
                    Push(event);
                }
            },
            [&]() {
                calls.push_back("prepare");
                return hollow::FrameView{list, &matrices, &lighting};
            });
    }
    const std::vector<std::string> expected{"update", "prepare", "update", "prepare", "update", "prepare"};
    Require(calls == expected, "update and prepare must alternate, update first, once per frame");
    Require(SDL_WasInit(0) == 0, "SDL subsystems leaked after the frame-contract check.");

    // The fixed-list overload keeps working.
    updates = 0;
    {
        hollow::Application application(logger, hollow::WindowConfig{});
        const SDL_WindowID id = CurrentWindowId();
        const hollow::FrameMatrices matrices;
        const hollow::FrameLighting lighting;
        application.Run([&](double) {
            if (++updates == 2) {
                SDL_Event event{};
                event.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
                event.window.windowID = id;
                Push(event);
            }
        }, std::span<const hollow::RenderItem>{}, &matrices, &lighting);
    }
    Require(updates == 2, "The fixed-list overload did not run to the close request.");

    // Invalid callbacks are rejected before the loop starts; failures in either callback propagate.
    {
        hollow::Application application(logger, hollow::WindowConfig{});
        const auto expectInvalid = [&](const std::function<void(double)>& update,
                                       const std::function<hollow::FrameView()>& prepare, const char* what) {
            bool rejected = false;
            try {
                application.Run(update, prepare);
            } catch (const std::invalid_argument&) {
                rejected = true;
            }
            Require(rejected, what);
        };
        expectInvalid([](double) {}, {}, "An empty prepare callback was accepted.");
        expectInvalid({}, [] { return hollow::FrameView{}; }, "An empty update callback was accepted.");

        bool propagated = false;
        try {
            application.Run([](double) {}, []() -> hollow::FrameView { throw std::runtime_error("prepare failure"); });
        } catch (const std::runtime_error& error) {
            propagated = std::string(error.what()) == "prepare failure";
        }
        Require(propagated, "The prepare callback's exception was not propagated.");
    }
    Require(SDL_WasInit(0) == 0, "SDL leaked after a prepare failure.");
}

}

int main(int, char*[]) {
    std::ostringstream log;
    hollow::Logger logger(log);
    try {
        CheckExit(logger, SDL_EVENT_QUIT, true);
        CheckExit(logger, SDL_EVENT_WINDOW_CLOSE_REQUESTED, false);
        CheckExit(logger, SDL_EVENT_KEY_DOWN, false);
        CheckIgnoredKeys(logger);
        CheckFailures(logger);
        CheckFrameContract(logger);
        std::cout << "PASS: application lifecycle, exit events, delta time, frame contract and failure cleanup\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n' << log.str();
        return EXIT_FAILURE;
    }
}
