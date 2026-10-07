#include "Engine/Core/Input.h"
#include "Engine/Core/Logger.h"
#include "Engine/Core/SdlContext.h"
#include "Engine/Core/Window.h"
#include "Engine/World/Camera.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_scancode.h>

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {
void Require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void Near(float actual, float expected, float tolerance, const char* message) {
    if (std::abs(actual - expected) > tolerance) {
        throw std::runtime_error(message);
    }
}

void TestCamera() {
    using hollow::Camera;
    Camera initial;
    Near(initial.Position().x, 0.0f, 0.001f, "Initial camera X is incorrect.");
    Near(initial.Position().y, 1.5f, 0.001f, "Initial camera Y is incorrect.");
    Near(initial.Position().z, -4.0f, 0.001f, "Initial camera Z is incorrect.");

    Camera forward;
    forward.Move(1.0f, 0.0f, 0.0f, 0.1f, 5.0f);
    Near(forward.Position().z, -3.5f, 0.001f, "Forward movement is incorrect.");

    Camera right;
    right.Move(0.0f, 1.0f, 0.0f, 0.1f, 5.0f);
    Near(right.Position().x, 0.5f, 0.001f, "Right movement is incorrect.");

    Camera diagonal;
    diagonal.Move(1.0f, 1.0f, 0.0f, 0.1f, 5.0f);
    Near(diagonal.Position().x * diagonal.Position().x +
             (diagonal.Position().z + 4.0f) * (diagonal.Position().z + 4.0f),
         0.25f, 0.001f, "Diagonal movement was not normalized.");

    Camera threeDimensional;
    threeDimensional.Move(1.0f, 1.0f, 1.0f, 0.1f, 5.0f);
    Near(threeDimensional.Position().x * threeDimensional.Position().x +
             (threeDimensional.Position().y - 1.5f) * (threeDimensional.Position().y - 1.5f) +
             (threeDimensional.Position().z + 4.0f) * (threeDimensional.Position().z + 4.0f),
         0.25f, 0.001f, "Three-dimensional movement was not normalized.");

    Camera fineSteps;
    fineSteps.Move(1.0f, 0.0f, 0.0f, 0.1f, 5.0f);
    for (int i = 0; i < 10; ++i) {
        fineSteps.Move(1.0f, 0.0f, 0.0f, 0.01f, 5.0f);
    }
    Near(fineSteps.Position().z, -3.0f, 0.001f, "Timestep movement is inconsistent.");

    Camera angles;
    hollow::Camera mouseDirection;
    mouseDirection.Look(0.0f, -10.0f);
    Require(mouseDirection.Pitch() > 0.0f, "Mouse up did not raise camera pitch.");
    mouseDirection.Look(0.0f, 20.0f);
    Require(mouseDirection.Pitch() < 0.0f, "Mouse down did not lower camera pitch.");

    angles.Look(0.0f, 10000.0f);
    Require(angles.Pitch() > -1.6f, "Pitch upper clamp failed.");
    angles.Look(0.0f, -20000.0f);
    Require(angles.Pitch() < 1.6f, "Pitch lower clamp failed.");
    angles.Look(1000000.0f, 0.0f);
    Require(std::abs(angles.Yaw()) <= 3.1416f, "Yaw wrapping failed.");

    const DirectX::XMFLOAT4X4 view = [&] {
        DirectX::XMFLOAT4X4 result{};
        DirectX::XMStoreFloat4x4(&result, angles.View());
        return result;
    }();
    const float* values = &view._11;
    for (int i = 0; i < 16; ++i) {
        Require(std::isfinite(values[i]), "View matrix contains a non-finite value.");
    }
}

void TestInputFocus() {
    std::ostringstream log;
    hollow::Logger logger(log);
    hollow::SdlContext sdl(logger);
    hollow::Window window(logger, hollow::WindowConfig{});
    hollow::Input input(logger, window.Handle());
    const bool initiallyRelative = input.RelativeMouseModeActive();
    Require(initiallyRelative == SDL_GetWindowRelativeMouseMode(window.Handle()),
            "Initial relative mouse mode state is inconsistent.");

    SDL_Event lost{};
    lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    lost.window.windowID = window.Id();
    input.HandleEvent(lost);
    input.Update();
    Require(!input.IsKeyDown(SDL_SCANCODE_W), "Input remained active after focus loss.");
    Require(input.MouseDeltaX() == 0.0f && input.MouseDeltaY() == 0.0f,
            "Mouse delta survived focus loss.");

    SDL_Event gained{};
    gained.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
    gained.window.windowID = window.Id();
    input.HandleEvent(gained);
    input.Update();
    Require(!input.IsKeyDown(SDL_SCANCODE_W), "Input became stuck after focus regain.");
    Require(input.RelativeMouseModeActive() == SDL_GetWindowRelativeMouseMode(window.Handle()),
            "Synthetic focus regain left relative mouse mode state inconsistent.");

    const bool actualFocus = (SDL_GetWindowFlags(window.Handle()) & SDL_WINDOW_INPUT_FOCUS) != 0;
    if (actualFocus) {
        Require(input.RelativeMouseModeActive(),
                "Focused window did not regain usable relative mouse mode.");
    } else {
        std::cout << "INFO: synthetic focus test completed; OS window was not focused, "
                     "so relative mode usability was not asserted.\n";
    }
}
}

int main(int, char*[]) {
    try {
        TestCamera();
        TestInputFocus();
        std::cout << "PASS: camera movement, normalization, angles, view finiteness and input focus\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
