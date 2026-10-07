#include "Engine/Core/Logger.h"
#include "Engine/Core/SdlContext.h"
#include "Engine/Core/Window.h"
#include "Engine/Renderer/D3D11Renderer.h"
#include "Game/CubeGeometry.h"
#include "RendererTestAccess.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {

constexpr std::array<float, 4> ClearColor{0.18f, 0.28f, 0.38f, 1.0f};
constexpr float VerticalFieldOfView = DirectX::XM_PI / 3.0f;
constexpr std::array<hollow::ColoredVertex, 3> Triangle{{
    {{0.0f, 0.6f, 0.5f}, {1.0f, 0.0f, 0.0f, 1.0f}},
    {{0.6f, -0.6f, 0.5f}, {0.0f, 1.0f, 0.0f, 1.0f}},
    {{-0.6f, -0.6f, 0.5f}, {0.0f, 0.0f, 1.0f, 1.0f}}
}};
constexpr std::array<hollow::ColoredVertex, 6> Square{{
    {{-0.75f, 0.75f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}},
    {{0.75f, 0.75f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}},
    {{0.75f, -0.75f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}},
    {{-0.75f, 0.75f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}},
    {{0.75f, -0.75f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}},
    {{-0.75f, -0.75f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}}
}};

hollow::RenderTransform Transform(DirectX::FXMMATRIX matrix) {
    hollow::RenderTransform result;
    DirectX::XMStoreFloat4x4(&result.worldViewProjection, matrix);
    return result;
}

hollow::RenderTransform PerspectiveTransform(float aspectRatio) {
    return Transform(DirectX::XMMatrixTranslation(0.0f, 0.0f, 3.0f)
        * DirectX::XMMatrixPerspectiveFovLH(VerticalFieldOfView,
            aspectRatio, 0.1f, 100.0f));
}

std::array<hollow::ColoredVertex, 3> SolidTriangle(float depth,
        const std::array<float, 4>& color) {
    auto result = Triangle;
    for (auto& vertex : result) {
        vertex.position[2] = depth;
        vertex.color = color;
    }
    return result;
}

std::array<hollow::ColoredVertex, 6> JoinedTriangles(
        const std::array<hollow::ColoredVertex, 3>& first,
        const std::array<hollow::ColoredVertex, 3>& second) {
    std::array<hollow::ColoredVertex, 6> result;
    std::copy(first.begin(), first.end(), result.begin());
    std::copy(second.begin(), second.end(), result.begin() + 3);
    return result;
}

void Require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template <typename Operation>
void RequireInvalidArgument(Operation operation, const char* message) {
    try {
        operation();
    } catch (const std::invalid_argument&) {
        return;
    }
    throw std::runtime_error(message);
}

void PumpEvents() {
    SDL_Event event{};
    while (SDL_PollEvent(&event)) {
    }
}

template <typename Predicate>
bool WaitUntil(Predicate condition) {
    const Uint64 deadline = SDL_GetTicks() + 1000;
    do {
        PumpEvents();
        if (condition()) {
            return true;
        }
        SDL_Delay(10);
    } while (SDL_GetTicks() < deadline);
    return false;
}

void RequirePresentation(hollow::D3D11Renderer& renderer,
        const hollow::VertexBuffer* geometry,
        const hollow::RenderTransform& transform = {}) {
    Require(WaitUntil([&] { return renderer.RenderFrame(ClearColor, geometry, transform); }),
        "The visible window did not present a DirectX 11 frame.");
}

hollow::CapturedFrame CapturePresentedFrames(hollow::D3D11Renderer& renderer,
        const hollow::VertexBuffer* geometry,
        const hollow::RenderTransform& transform = {}) {
    // Exercise public presentation before reading another production draw before Present.
    for (int frame = 0; frame < 3; ++frame) {
        RequirePresentation(renderer, geometry, transform);
    }
    return hollow::RendererTestAccess::Capture(renderer, ClearColor, geometry, transform);
}

void RequirePixel(const hollow::CapturedFrame& frame, UINT x, UINT y,
        const std::array<int, 4>& expected, int tolerance, const char* label) {
    Require(x < frame.width && y < frame.height, "Pixel check lies outside the GPU capture.");
    const auto offset = (static_cast<std::size_t>(y) * frame.width + x) * 4;
    for (std::size_t channel = 0; channel < expected.size(); ++channel) {
        const int actual = frame.rgba[offset + channel];
        if (std::abs(actual - expected[channel]) > tolerance) {
            std::ostringstream message;
            message << label << " pixel (" << x << ", " << y << "), channel "
                    << channel << ": expected " << expected[channel] << " +/- "
                    << tolerance << ", actual " << actual << '.';
            throw std::runtime_error(message.str());
        }
    }
}

std::array<int, 4> ExpectedClearColor() {
    std::array<int, 4> result{};
    for (std::size_t channel = 0; channel < result.size(); ++channel) {
        result[channel] = static_cast<int>(std::lround(ClearColor[channel] * 255.0f));
    }
    return result;
}

void CheckTrianglePixels(const hollow::CapturedFrame& frame, int width, int height) {
    Require(frame.width == static_cast<UINT>(width)
        && frame.height == static_cast<UINT>(height),
        "GPU capture dimensions do not match the resized client area.");
    RequirePixel(frame, 10, 10, ExpectedClearColor(), 2, "Clear background");
    RequirePixel(frame, frame.width / 2, frame.height / 2,
        {128, 64, 64, 255}, 5, "Interpolated triangle center");
}

void CheckTransformUpload(hollow::D3D11Renderer& renderer,
        const hollow::VertexBuffer& geometry) {
    for (const float translation : {0.45f, -0.45f}) {
        const auto transform = Transform(DirectX::XMMatrixTranslation(translation, 0.0f, 0.0f));
        const auto frame = CapturePresentedFrames(renderer, &geometry, transform);
        const UINT translatedX = static_cast<UINT>(std::lround(
            (translation + 1.0f) * 0.5f * static_cast<float>(frame.width)));
        RequirePixel(frame, frame.width / 2, frame.height / 2,
            ExpectedClearColor(), 2, "Original triangle center after translation");
        RequirePixel(frame, translatedX, frame.height / 2,
            {128, 64, 64, 255}, 5, "Translated triangle center");
    }
    const auto restored = CapturePresentedFrames(renderer, &geometry);
    CheckTrianglePixels(restored, static_cast<int>(restored.width),
        static_cast<int>(restored.height));
}

void CheckDepth(hollow::D3D11Renderer& renderer) {
    const auto nearTriangle = SolidTriangle(0.2f, {1.0f, 0.0f, 0.0f, 1.0f});
    const auto farTriangle = SolidTriangle(0.8f, {0.0f, 0.0f, 1.0f, 1.0f});
    const auto nearFirst = renderer.CreateVertexBuffer(JoinedTriangles(nearTriangle, farTriangle));
    const auto farFirst = renderer.CreateVertexBuffer(JoinedTriangles(farTriangle, nearTriangle));
    for (const auto* geometry : {&nearFirst, &farFirst}) {
        const auto frame = CapturePresentedFrames(renderer, geometry);
        RequirePixel(frame, frame.width / 2, frame.height / 2,
            {255, 0, 0, 255}, 2, "Near triangle occluding far triangle");
    }
    const auto equalDepthBlue = SolidTriangle(0.2f, {0.0f, 0.0f, 1.0f, 1.0f});
    const auto equalDepth = renderer.CreateVertexBuffer(JoinedTriangles(nearTriangle, equalDepthBlue));
    const auto equal = CapturePresentedFrames(renderer, &equalDepth);
    RequirePixel(equal, equal.width / 2, equal.height / 2,
        {255, 0, 0, 255}, 2, "First triangle retained by strict LESS at equal depth");
    const auto nearOnly = renderer.CreateVertexBuffer(nearTriangle);
    const auto farOnly = renderer.CreateVertexBuffer(farTriangle);
    const auto first = CapturePresentedFrames(renderer, &nearOnly);
    RequirePixel(first, first.width / 2, first.height / 2,
        {255, 0, 0, 255}, 2, "Near triangle before depth clear");
    const auto next = CapturePresentedFrames(renderer, &farOnly);
    RequirePixel(next, next.width / 2, next.height / 2,
        {0, 0, 255, 255}, 2, "Far triangle after next-frame depth clear");
}

void CheckPerspective(hollow::D3D11Renderer& renderer,
        const hollow::VertexBuffer& square, int width, int height) {
    const float expectedAspect = static_cast<float>(width) / static_cast<float>(height);
    Require(std::abs(renderer.AspectRatio() - expectedAspect) < 0.0001f,
        "The renderer aspect ratio is stale after an SDL client resize.");
    const auto frame = CapturePresentedFrames(renderer, &square,
        PerspectiveTransform(renderer.AspectRatio()));
    Require(frame.width == static_cast<UINT>(width) && frame.height == static_cast<UINT>(height),
        "Perspective capture dimensions do not match the SDL client area.");
    RequirePixel(frame, frame.width / 2, frame.height / 2,
        {255, 255, 255, 255}, 2, "Perspective square center");
    RequirePixel(frame, 10, 10, ExpectedClearColor(), 2, "Perspective background");

    UINT left = frame.width;
    UINT right = 0;
    UINT top = frame.height;
    UINT bottom = 0;
    bool found = false;
    for (UINT y = 0; y < frame.height; ++y) {
        for (UINT x = 0; x < frame.width; ++x) {
            const auto offset = (static_cast<std::size_t>(y) * frame.width + x) * 4;
            if (frame.rgba[offset] > 240 && frame.rgba[offset + 1] > 240
                    && frame.rgba[offset + 2] > 240) {
                left = (std::min)(left, x);
                right = (std::max)(right, x);
                top = (std::min)(top, y);
                bottom = (std::max)(bottom, y);
                found = true;
            }
        }
    }
    Require(found, "The perspective projection did not draw a visible square.");
    const int pixelWidth = static_cast<int>(right - left + 1);
    const int pixelHeight = static_cast<int>(bottom - top + 1);
    Require(std::abs(pixelWidth - pixelHeight) <= 2,
        "The perspective projection stretched the square after a window resize.");
    const int expectedExtent = static_cast<int>(std::lround(
        static_cast<float>(height) * 0.75f / (3.0f * std::tan(VerticalFieldOfView * 0.5f))));
    Require(std::abs(pixelHeight - expectedExtent) <= 3,
        "The perspective square has the wrong projected extent.");
}

hollow::CapturedFrame CaptureCube(hollow::D3D11Renderer& renderer) {
    const auto cube = renderer.CreateVertexBuffer(hollow::game::CubeVertices);
    // Fixed pose for a reproducible capture of the same cube geometry used by Game.
    const auto world = DirectX::XMMatrixRotationX(0.175f) * DirectX::XMMatrixRotationY(0.35f);
    const auto view = DirectX::XMMatrixLookAtLH(
        DirectX::XMVectorSet(0.0f, 1.5f, -4.0f, 1.0f), DirectX::XMVectorZero(),
        DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f));
    const auto projection = DirectX::XMMatrixPerspectiveFovLH(VerticalFieldOfView,
        renderer.AspectRatio(), 0.1f, 100.0f);
    auto frame = CapturePresentedFrames(renderer, &cube, Transform(world * view * projection));
    RequirePixel(frame, 10, 10, ExpectedClearColor(), 2, "Cube background");
    const auto center = (static_cast<std::size_t>(frame.height / 2) * frame.width
        + frame.width / 2) * 4;
    const auto clear = ExpectedClearColor();
    bool foreground = false;
    for (std::size_t channel = 0; channel < 3; ++channel) {
        foreground = foreground || std::abs(static_cast<int>(frame.rgba[center + channel])
            - clear[channel]) > 2;
    }
    Require(foreground, "The production cube did not cover the camera target.");
    return frame;
}

void WriteCapture(const hollow::CapturedFrame& frame, const char* path) {
    std::ofstream output(path, std::ios::binary);
    if (!output) {
        throw std::runtime_error("Cannot open the requested GPU capture file.");
    }
    output << "P6\n" << frame.width << ' ' << frame.height << "\n255\n";
    for (std::size_t pixel = 0; pixel < frame.rgba.size(); pixel += 4) {
        output.write(reinterpret_cast<const char*>(frame.rgba.data() + pixel), 3);
    }
    output.close();
    if (!output) {
        throw std::runtime_error("Cannot write the requested GPU capture file.");
    }
}

void CheckNullWindow(hollow::Logger& logger) {
    RequireInvalidArgument([&] { hollow::D3D11Renderer renderer(logger, nullptr); },
        "A null SDL window was accepted by the renderer.");
    Require(SDL_WasInit(0) == 0, "The renderer initialized SDL for a null window.");
}

void CheckRenderer(hollow::Logger& logger, const char* capturePath) {
    {
        hollow::SdlContext sdl(logger);
        hollow::WindowConfig config;
        config.title = "Hollow Engine - DirectX 11 3D integration test";
        config.width = 800;
        config.height = 600;
        hollow::Window window(logger, config);
        SDL_Window* handle = window.Handle();
        hollow::D3D11Renderer renderer(logger, handle);

        RequireInvalidArgument([&] { (void)renderer.CreateVertexBuffer({}); },
            "The renderer accepted an empty vertex buffer.");
        RequireInvalidArgument([&] {
            (void)renderer.CreateVertexBuffer(std::span<const hollow::ColoredVertex>(Triangle).first(2));
        }, "The renderer accepted an incomplete triangle list.");
        auto original = renderer.CreateVertexBuffer(Triangle);
        auto geometry = std::move(original);
        RequireInvalidArgument([&] { (void)renderer.RenderFrame(ClearColor, &original); },
            "The renderer accepted a moved-from vertex buffer.");

        SDL_RaiseWindow(handle);
        const auto initial = CapturePresentedFrames(renderer, &geometry);
        CheckTrianglePixels(initial, 800, 600);
        CheckTransformUpload(renderer, geometry);
        CheckDepth(renderer);
        const auto square = renderer.CreateVertexBuffer(Square);
        CheckPerspective(renderer, square, 800, 600);
        const auto cubeFrame = CaptureCube(renderer);
        if (capturePath) {
            WriteCapture(cubeFrame, capturePath);
        }

        // Repeated resizing exercises release of the bound back buffer before ResizeBuffers.
        constexpr std::array<std::array<int, 2>, 4> sizes{{
            {640, 480}, {1024, 576}, {800, 600}, {640, 480}
        }};
        for (const auto& size : sizes) {
            Require(SDL_SetWindowSize(handle, size[0], size[1]),
                "SDL could not resize the test window.");
            Require(WaitUntil([&] {
                int width = 0;
                int height = 0;
                return SDL_GetWindowSizeInPixels(handle, &width, &height)
                    && width == size[0] && height == size[1];
            }), "The requested client size was not observed.");
            CheckTrianglePixels(CapturePresentedFrames(renderer, &geometry), size[0], size[1]);
            CheckPerspective(renderer, square, size[0], size[1]);
        }

        const auto clearOnly = CapturePresentedFrames(renderer, nullptr);
        RequirePixel(clearOnly, clearOnly.width / 2, clearOnly.height / 2,
            ExpectedClearColor(), 2, "Clear-only center after triangle rendering");
        CheckTrianglePixels(CapturePresentedFrames(renderer, &geometry), 640, 480);

        Require(SDL_HideWindow(handle), "SDL could not hide the test window.");
        Require(WaitUntil([&] {
            return (SDL_GetWindowFlags(handle) & SDL_WINDOW_HIDDEN) != 0;
        }), "The hidden window state was not observed.");
        Require(!renderer.RenderFrame(ClearColor, &geometry),
            "The renderer presented a hidden window.");
        Require(SDL_ShowWindow(handle), "SDL could not show the test window.");
        SDL_RaiseWindow(handle);
        CheckTrianglePixels(CapturePresentedFrames(renderer, &geometry), 640, 480);

        const bool minimized = SDL_MinimizeWindow(handle) && WaitUntil([&] {
            return (SDL_GetWindowFlags(handle) & SDL_WINDOW_MINIMIZED) != 0;
        });
        if (minimized) {
            Require(!renderer.RenderFrame(ClearColor, &geometry),
                "The renderer presented a minimized window.");
        } else {
            std::cout << "SKIP: Windows did not expose the requested minimized state.\n";
        }
        Require(SDL_RestoreWindow(handle), "SDL could not restore the test window.");
        SDL_RaiseWindow(handle);
        CheckTrianglePixels(CapturePresentedFrames(renderer, &geometry), 640, 480);
    }
    Require(SDL_WasInit(0) == 0, "SDL subsystems leaked after renderer shutdown.");
}

} // namespace

int main(int argc, char* argv[]) {
    std::ostringstream log;
    hollow::Logger logger(log);
    try {
        const char* capturePath = nullptr;
        if (argc == 3 && std::string_view(argv[1]) == "--capture") {
            capturePath = argv[2];
        } else if (argc != 1) {
            throw std::invalid_argument("Usage: HollowRendererSmoke [--capture output.ppm]");
        }
        CheckNullWindow(logger);
        CheckRenderer(logger, capturePath);
        std::cout << "PASS: DirectX 11 initialization, vertex buffer validation and move, "
                     "GPU triangle pixels, matrix uploads, depth order and clear, "
                     "perspective and aspect resize, production cube, clear-only rendering, repeated resize, "
                     "visibility, restore and shutdown\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n' << log.str();
        return EXIT_FAILURE;
    }
}
