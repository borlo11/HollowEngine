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
#include <limits>
#include <memory>
#include <numbers>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <utility>

namespace {
constexpr std::array<float, 4> ClearColor{0.18f, 0.28f, 0.38f, 1.0f};
constexpr float Fov = DirectX::XM_PI / 3.0f;
// These shapes are drawn unlit with identity matrices (the camera looks along +Z), so their
// normals point back at the camera: (0, 0, -1).
constexpr std::array<hollow::ColoredVertex, 3> Triangle{{
    {{0.0f, 0.6f, 0.5f}, {1.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}},
    {{0.6f, -0.6f, 0.5f}, {0.0f, 1.0f, 0.0f, 1.0f}, {0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}},
    {{-0.6f, -0.6f, 0.5f}, {0.0f, 0.0f, 1.0f, 1.0f}, {0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}}
}};
constexpr std::array<hollow::ColoredVertex, 4> QuadWhite{{
    {{-0.35f, 0.35f, 0.5f}, {1, 1, 1, 1}, {0, 0}, {0, 0, -1}},
    {{0.35f, 0.35f, 0.5f}, {1, 1, 1, 1}, {0, 0}, {0, 0, -1}},
    {{0.35f, -0.35f, 0.5f}, {1, 1, 1, 1}, {0, 0}, {0, 0, -1}},
    {{-0.35f, -0.35f, 0.5f}, {1, 1, 1, 1}, {0, 0}, {0, 0, -1}}
}};
constexpr std::array<std::uint32_t, 6> QuadIndices{{0, 1, 2, 0, 2, 3}};

void Require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template <typename Operation>
void RequireInvalidArgument(Operation operation, const char* message) {
    try { operation(); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error(message);
}

std::array<int, 4> ClearPixels() { return {46, 71, 97, 255}; }

void RequirePixel(const hollow::CapturedFrame& frame, UINT x, UINT y,
                  const std::array<int, 4>& expected, int tolerance, const char* label) {
    Require(x < frame.width && y < frame.height, "Pixel lies outside capture.");
    const auto offset = (static_cast<std::size_t>(y) * frame.width + x) * 4;
    for (std::size_t channel = 0; channel < expected.size(); ++channel) {
        if (std::abs(static_cast<int>(frame.rgba[offset + channel]) - expected[channel]) > tolerance) {
            std::ostringstream message;
            const auto actualOffset = (static_cast<std::size_t>(y) * frame.width + x) * 4;
            message << label << " pixel mismatch at (" << x << "," << y << ") actual ("
                    << static_cast<int>(frame.rgba[actualOffset]) << ","
                    << static_cast<int>(frame.rgba[actualOffset + 1]) << ","
                    << static_cast<int>(frame.rgba[actualOffset + 2]) << ","
                    << static_cast<int>(frame.rgba[actualOffset + 3]) << ")";
            throw std::runtime_error(message.str());
        }
    }
}

void PumpEvents() { SDL_Event event{}; while (SDL_PollEvent(&event)) {} }

template <typename Predicate>
bool WaitUntil(Predicate condition) {
    const Uint64 deadline = SDL_GetTicks() + 1000;
    do { PumpEvents(); if (condition()) return true; SDL_Delay(10); }
    while (SDL_GetTicks() < deadline);
    return false;
}

DirectX::XMFLOAT4X4 Translation(float x, float y = 0.0f, float z = 0.0f) {
    DirectX::XMFLOAT4X4 result{};
    DirectX::XMStoreFloat4x4(&result, DirectX::XMMatrixTranslation(x, y, z));
    return result;
}

hollow::FrameMatrices IdentityFrame() { return {}; }

hollow::FrameMatrices PerspectiveFrame(hollow::D3D11Renderer& renderer, float z = 3.0f) {
    hollow::FrameMatrices result{};
    DirectX::XMStoreFloat4x4(&result.view, DirectX::XMMatrixTranslation(0.0f, 0.0f, z));
    DirectX::XMStoreFloat4x4(&result.projection,
        DirectX::XMMatrixPerspectiveFovLH(Fov, renderer.AspectRatio(), 0.1f, 100.0f));
    return result;
}

hollow::CapturedFrame Capture(hollow::D3D11Renderer& renderer,
        std::span<const hollow::RenderItem> items, const hollow::FrameMatrices& frame,
        bool presentFirst = true) {
    if (presentFirst) {
        Require(WaitUntil([&] { return renderer.RenderFrame(ClearColor, items, frame); }),
            "Visible window did not present a frame.");
    }
    return hollow::RendererTestAccess::Capture(renderer, ClearColor, items, frame);
}

hollow::MeshHandle MakeMesh(hollow::D3D11Renderer& renderer,
        std::span<const hollow::ColoredVertex> vertices,
        std::span<const std::uint32_t> indices = {}) {
    auto vertexBuffer = renderer.CreateVertexBuffer(vertices);
    if (indices.empty()) return renderer.CreateMesh(std::move(vertexBuffer));
    auto indexBuffer = renderer.CreateIndexBuffer(indices);
    return renderer.CreateMesh(std::move(vertexBuffer), std::move(indexBuffer));
}

std::array<hollow::ColoredVertex, 3> SolidTriangle(float depth, std::array<float, 4> color) {
    auto result = Triangle;
    for (auto& vertex : result) { vertex.position[2] = depth; vertex.color = color; }
    return result;
}

std::array<hollow::ColoredVertex, 6> JoinedTriangles(
        const std::array<hollow::ColoredVertex, 3>& first,
        const std::array<hollow::ColoredVertex, 3>& second) {
    std::array<hollow::ColoredVertex, 6> result{};
    std::copy(first.begin(), first.end(), result.begin());
    std::copy(second.begin(), second.end(), result.begin() + 3);
    return result;
}

void WriteCapture(const hollow::CapturedFrame& frame, const char* path) {
    std::ofstream output(path, std::ios::binary);
    Require(output.good(), "Cannot open GPU capture path.");
    output << "P6\n" << frame.width << ' ' << frame.height << "\n255\n";
    for (std::size_t pixel = 0; pixel < frame.rgba.size(); pixel += 4) {
        output.write(reinterpret_cast<const char*>(frame.rgba.data() + pixel), 3);
    }
}

void CheckMoveSemantics(hollow::D3D11Renderer& renderer) {
    static_assert(std::is_move_constructible_v<hollow::VertexBuffer>);
    static_assert(std::is_move_assignable_v<hollow::VertexBuffer>);
    static_assert(std::is_move_constructible_v<hollow::IndexBuffer>);
    static_assert(std::is_move_assignable_v<hollow::IndexBuffer>);
    static_assert(!std::is_copy_constructible_v<hollow::VertexBuffer>);
    static_assert(!std::is_copy_constructible_v<hollow::IndexBuffer>);
    static_assert(!std::is_copy_constructible_v<hollow::Mesh>);
    static_assert(!std::is_move_constructible_v<hollow::Mesh>);

    auto source = renderer.CreateVertexBuffer(QuadWhite);
    auto moved = std::move(source);
    Require(source.VertexCount() == 0 && moved.VertexCount() == 4, "Vertex move constructor counts incorrect.");
    auto destination = renderer.CreateVertexBuffer(Triangle);
    destination = std::move(moved);
    Require(moved.VertexCount() == 0 && destination.VertexCount() == 4, "Vertex move assignment failed.");
    destination = std::move(destination);
    Require(destination.VertexCount() == 4, "Vertex self move corrupted destination.");

    auto indexSource = renderer.CreateIndexBuffer(QuadIndices);
    auto indexMoved = std::move(indexSource);
    Require(indexSource.IndexCount() == 0 && indexMoved.IndexCount() == 6, "Index move constructor counts incorrect.");
    auto indexDestination = renderer.CreateIndexBuffer(QuadIndices);
    indexDestination = std::move(indexMoved);
    Require(indexMoved.IndexCount() == 0 && indexDestination.IndexCount() == 6, "Index move assignment failed.");
    indexDestination = std::move(indexDestination);
    Require(indexDestination.IndexCount() == 6, "Index self move corrupted destination.");

    auto movedMesh = renderer.CreateMesh(std::move(destination), std::move(indexDestination));
    Require(movedMesh && movedMesh->IsIndexed(), "Moved-to buffers did not render as mesh.");
    std::array<hollow::RenderItem, 1> movedItem{{{movedMesh}}};
    const auto movedFrame = Capture(renderer, movedItem, IdentityFrame());
    RequirePixel(movedFrame, 400, 300, {255, 255, 255, 255}, 3, "rendered moved-to mesh");
    RequireInvalidArgument([&] { (void)renderer.CreateMesh(std::move(source)); },
        "Moved-from vertex buffer was accepted.");
}

void CheckDepth(hollow::D3D11Renderer& renderer) {
    const auto red = SolidTriangle(0.0f, {1, 0, 0, 1});
    const auto blue = SolidTriangle(0.0f, {0, 0, 1, 1});
    auto nearRed = MakeMesh(renderer, red);
    auto farBlue = MakeMesh(renderer, blue);
    std::array<hollow::RenderItem, 2> farNear{{
        {farBlue, Translation(0, 0, 0.8f)}, {nearRed, Translation(0, 0, 0.2f)}}};
    std::array<hollow::RenderItem, 2> nearFar{{
        {nearRed, Translation(0, 0, 0.2f)}, {farBlue, Translation(0, 0, 0.8f)}}};
    const auto identity = IdentityFrame();
    RequirePixel(Capture(renderer, farNear, identity), 400, 300, {255, 0, 0, 255}, 2, "red over blue far-near");
    RequirePixel(Capture(renderer, nearFar, identity), 400, 300, {255, 0, 0, 255}, 2, "red over blue near-far");

    auto equalBlue = MakeMesh(renderer, SolidTriangle(0.0f, {0, 0, 1, 1}));
    std::array<hollow::RenderItem, 2> equal{{{nearRed, Translation(0, 0, 0.2f)}, {equalBlue, Translation(0, 0, 0.2f)}}};
    RequirePixel(Capture(renderer, equal, identity), 400, 300, {255, 0, 0, 255}, 2, "strict LESS first object");

    std::array<hollow::RenderItem, 1> onlyFar{{{farBlue, Translation(0, 0, 0.8f)}}};
    RequirePixel(Capture(renderer, onlyFar, identity), 400, 300, {0, 0, 255, 255}, 2, "blue after depth clear");
}

void CheckPerspectiveAndResize(hollow::D3D11Renderer& renderer, SDL_Window* window,
        const hollow::MeshHandle& squareMesh) {
    constexpr std::array<std::array<int, 2>, 4> sizes{{
        {640, 480}, {1024, 576}, {800, 600}, {640, 480}}};
    float referenceHeightRatio = 0.0f;
    for (const auto& size : sizes) {
        Require(SDL_SetWindowSize(window, size[0], size[1]), "SDL resize request failed.");
        SDL_Delay(40);
        const float aspect = static_cast<float>(size[0]) / static_cast<float>(size[1]);
        Require(std::abs(renderer.AspectRatio() - aspect) < 0.01f, "Aspect ratio did not update.");
        const auto frame = PerspectiveFrame(renderer);
        std::array<hollow::RenderItem, 2> items{{
            {squareMesh, Translation(-0.8f)}, {squareMesh, Translation(0.8f)}}};
        auto captured = Capture(renderer, items, frame);
        Require(captured.width == static_cast<UINT>(size[0]) && captured.height == static_cast<UINT>(size[1]),
            "Resize dimensions incorrect.");
        RequirePixel(captured, captured.width / 2, captured.height / 2,
            ClearPixels(), 2, "perspective gap");
        UINT leftMinX = captured.width, leftMaxX = 0, leftMinY = captured.height, leftMaxY = 0;
        UINT rightMinX = captured.width, rightMaxX = 0, rightMinY = captured.height, rightMaxY = 0;
        bool foundLeft = false; bool foundRight = false;
        for (UINT y = 0; y < captured.height; ++y) {
            for (UINT x = 0; x < captured.width; ++x) {
                const auto o = (static_cast<std::size_t>(y) * captured.width + x) * 4;
                const bool white = captured.rgba[o] > 240 && captured.rgba[o+1] > 240 && captured.rgba[o+2] > 240;
                if (!white) continue;
                if (x < captured.width / 2) {
                    leftMinX = (std::min)(leftMinX, x); leftMaxX = (std::max)(leftMaxX, x);
                    leftMinY = (std::min)(leftMinY, y); leftMaxY = (std::max)(leftMaxY, y); foundLeft = true;
                } else {
                    rightMinX = (std::min)(rightMinX, x); rightMaxX = (std::max)(rightMaxX, x);
                    rightMinY = (std::min)(rightMinY, y); rightMaxY = (std::max)(rightMaxY, y); foundRight = true;
                }
            }
        }
        Require(foundLeft && foundRight, "Both perspective instances were not visible.");
        const auto checkSquare = [](UINT minX, UINT maxX, UINT minY, UINT maxY, const char* label) {
            const int width = static_cast<int>(maxX - minX + 1);
            const int height = static_cast<int>(maxY - minY + 1);
            Require(std::abs(width - height) <= 3, label);
        };
        checkSquare(leftMinX, leftMaxX, leftMinY, leftMaxY, "Left perspective quad became rectangular.");
        checkSquare(rightMinX, rightMaxX, rightMinY, rightMaxY, "Right perspective quad became rectangular.");
        const float heightRatio = static_cast<float>(leftMaxY - leftMinY + 1)
            / static_cast<float>(captured.height);
        if (referenceHeightRatio == 0.0f) referenceHeightRatio = heightRatio;
        Require(std::abs(heightRatio - referenceHeightRatio) <= 0.01f,
            "Perspective quad projected extent changed unexpectedly after resize.");
    }
}

void CheckRenderer(hollow::Logger& logger, const char* capturePath) {
    hollow::SdlContext sdl(logger);
    hollow::WindowConfig config; config.title = "Hollow Engine 0.06 renderer test"; config.width = 800; config.height = 600;
    hollow::Window window(logger, config);
    hollow::D3D11Renderer renderer(logger, window.Handle());
    SDL_RaiseWindow(window.Handle());
    const auto identity = IdentityFrame();

    RequireInvalidArgument([&] { (void)renderer.CreateVertexBuffer({}); }, "Empty vertex buffer accepted.");
    auto fourVertices = renderer.CreateVertexBuffer(QuadWhite);
    Require(fourVertices.VertexCount() == 4, "Four-vertex buffer was rejected.");
    RequireInvalidArgument([&] { (void)renderer.CreateIndexBuffer({}); }, "Empty index buffer accepted.");
    RequireInvalidArgument([&] { (void)renderer.CreateIndexBuffer(std::span<const std::uint32_t>(QuadIndices).first(4)); }, "Incomplete index list accepted.");

    auto indexedQuad = MakeMesh(renderer, QuadWhite, QuadIndices);
    std::array<hollow::RenderItem, 1> quadItem{{{indexedQuad}}};
    auto quadFrame = Capture(renderer, quadItem, identity);
    UINT minX=quadFrame.width, maxX=0, minY=quadFrame.height, maxY=0; bool foundWhite=false;
    for(UINT y=0;y<quadFrame.height;++y) for(UINT x=0;x<quadFrame.width;++x){const auto o=(static_cast<std::size_t>(y)*quadFrame.width+x)*4; if(quadFrame.rgba[o]>240&&quadFrame.rgba[o+1]>240&&quadFrame.rgba[o+2]>240){minX=(std::min)(minX,x);maxX=(std::max)(maxX,x);minY=(std::min)(minY,y);maxY=(std::max)(maxY,y);foundWhite=true;}}
    if(!foundWhite){throw std::runtime_error("indexed quad produced no white pixels");}
    RequirePixel(quadFrame, (minX+maxX)/2-40, (minY+maxY)/2-40, {255,255,255,255}, 3, "indexed first triangle");
    RequirePixel(quadFrame, (minX+maxX)/2+40, (minY+maxY)/2+40, {255,255,255,255}, 3, "indexed second triangle");
    RequirePixel(quadFrame, 400, 100, ClearPixels(), 2, "indexed quad outside");

    auto redQuad = std::array<hollow::ColoredVertex, 4>{
        hollow::ColoredVertex{{-0.3f,0.3f,0.5f},{1,0,0,1},{0,0},{0,0,-1}},
        hollow::ColoredVertex{{0.3f,0.3f,0.5f},{1,0,0,1},{0,0},{0,0,-1}},
        hollow::ColoredVertex{{0.3f,-0.3f,0.5f},{1,0,0,1},{0,0},{0,0,-1}},
        hollow::ColoredVertex{{-0.3f,-0.3f,0.5f},{1,0,0,1},{0,0},{0,0,-1}}};
    auto blueTriangle = SolidTriangle(0.5f, {0,0,1,1});
    auto redMesh = MakeMesh(renderer, redQuad, QuadIndices);
    auto blueMesh = MakeMesh(renderer, blueTriangle);
    std::array<hollow::RenderItem, 2> distinct{{{redMesh, Translation(-0.6f)}, {blueMesh, Translation(0.6f)}}};
    auto distinctFrame = Capture(renderer, distinct, identity);
    RequirePixel(distinctFrame, 160, 300, {255,0,0,255}, 3, "left red world");
    RequirePixel(distinctFrame, 640, 300, {0,0,255,255}, 3, "right blue world");
    std::swap(distinct[0].world, distinct[1].world);
    auto swapped = Capture(renderer, distinct, identity);
    RequirePixel(swapped, 160, 300, {0,0,255,255}, 3, "swapped blue world");
    RequirePixel(swapped, 640, 300, {255,0,0,255}, 3, "swapped red world");

    auto sharedOrigin = MakeMesh(renderer, QuadWhite, QuadIndices);
    std::array<hollow::RenderItem, 2> sharedItems{{{sharedOrigin, Translation(-0.6f)}, {sharedOrigin, Translation(0.6f)}}};
    sharedOrigin.reset();
    auto sharedFrame = Capture(renderer, sharedItems, identity);
    RequirePixel(sharedFrame, 160, 300, {255,255,255,255}, 3, "shared left mesh");
    RequirePixel(sharedFrame, 640, 300, {255,255,255,255}, 3, "shared right mesh");

    std::array<hollow::RenderItem, 2> indexedThenNon{{{redMesh, Translation(-0.6f)}, {blueMesh, Translation(0.6f)}}};
    auto mixed = Capture(renderer, indexedThenNon, identity);
    RequirePixel(mixed, 160, 300, {255,0,0,255}, 3, "indexed first mixed");
    RequirePixel(mixed, 640, 300, {0,0,255,255}, 3, "non-indexed second mixed");
    std::array<hollow::RenderItem, 2> nonIndexedThenIndexed{{{blueMesh, Translation(-0.6f)}, {redMesh, Translation(0.6f)}}};
    mixed = Capture(renderer, nonIndexedThenIndexed, identity);
    RequirePixel(mixed, 160, 300, {0,0,255,255}, 3, "non-indexed first mixed");
    RequirePixel(mixed, 640, 300, {255,0,0,255}, 3, "indexed second mixed");

    CheckMoveSemantics(renderer);
    auto movedFromVertices = renderer.CreateVertexBuffer(Triangle);
    auto movedFromIndices = renderer.CreateIndexBuffer(std::array<std::uint32_t, 3>{{0,1,2}});
    auto validVertexCount = movedFromVertices.VertexCount();
    auto movedIndex = std::move(movedFromIndices);
    RequireInvalidArgument([&] { (void)renderer.CreateMesh(std::move(movedFromVertices), std::move(movedFromIndices)); },
        "Moved-from index buffer accepted by mesh factory.");
    Require(validVertexCount == 3 && movedFromVertices.VertexCount() == 3,
        "Vertex buffer was consumed before moved-from index validation.");

    auto badVertices = renderer.CreateVertexBuffer(QuadWhite);
    auto badIndex = renderer.CreateIndexBuffer(std::array<std::uint32_t, 6>{{0,1,4,0,1,2}});
    RequireInvalidArgument([&] { (void)renderer.CreateMesh(std::move(badVertices), std::move(badIndex)); },
        "maxIndex == vertexCount accepted.");
    auto maxVertices = renderer.CreateVertexBuffer(QuadWhite);
    auto maxIndices = renderer.CreateIndexBuffer(std::array<std::uint32_t, 6>{{0,1,std::numeric_limits<std::uint32_t>::max(),0,1,2}});
    RequireInvalidArgument([&] { (void)renderer.CreateMesh(std::move(maxVertices), std::move(maxIndices)); },
        "UINT32_MAX index accepted.");

    std::array<hollow::RenderItem, 1> invalidItem{};
    RequireInvalidArgument([&] { (void)renderer.RenderFrame(ClearColor, invalidItem, identity); }, "Null RenderItem accepted.");
    auto clearOnly = Capture(renderer, {}, identity);
    RequirePixel(clearOnly, 400, 300, ClearPixels(), 2, "clear-only frame");
    Require(WaitUntil([&] { return renderer.RenderFrame(ClearColor, quadItem, identity); }), "Public presentation failed after clear-only.");
    auto restored = Capture(renderer, quadItem, identity);
    RequirePixel(restored, 400, 300, {255,255,255,255}, 3, "geometry after clear-only");

    CheckDepth(renderer);

    auto perspectiveSquare = MakeMesh(renderer, QuadWhite, QuadIndices);
    CheckPerspectiveAndResize(renderer, window.Handle(), perspectiveSquare);

    auto productionVertices = renderer.CreateVertexBuffer(hollow::game::CubeVertices);
    auto productionIndices = renderer.CreateIndexBuffer(hollow::game::CubeIndices);
    auto productionCube = renderer.CreateMesh(std::move(productionVertices), std::move(productionIndices));
    std::array<hollow::RenderItem, 1> productionItem{{{productionCube}}};
    auto productionFrame = Capture(renderer, productionItem, PerspectiveFrame(renderer));
    bool foreground = false;
    for (std::size_t i = 0; i < 3; ++i) foreground = foreground || std::abs(int(productionFrame.rgba[(productionFrame.height/2*productionFrame.width+productionFrame.width/2)*4+i]) - ClearPixels()[i]) > 3;
    Require(foreground, "Production indexed cube was not visible.");
    if (capturePath) WriteCapture(productionFrame, capturePath);

    Require(SDL_HideWindow(window.Handle()), "Hide failed.");
    Require(WaitUntil([&] { return (SDL_GetWindowFlags(window.Handle()) & SDL_WINDOW_HIDDEN) != 0; }), "Hidden state not observed.");
    Require(!renderer.RenderFrame(ClearColor, quadItem, identity), "Renderer presented hidden window.");
    Require(SDL_ShowWindow(window.Handle()), "Show failed."); SDL_RaiseWindow(window.Handle());
    Require(WaitUntil([&] { return renderer.RenderFrame(ClearColor, quadItem, identity); }), "Presentation after show failed.");

    const bool minimized = SDL_MinimizeWindow(window.Handle()) && WaitUntil([&] {
        return (SDL_GetWindowFlags(window.Handle()) & SDL_WINDOW_MINIMIZED) != 0; });
    if (minimized) Require(!renderer.RenderFrame(ClearColor, quadItem, identity), "Renderer presented minimized window.");
    else std::cout << "SKIP: Windows did not expose requested minimized state.\n";
    Require(SDL_RestoreWindow(window.Handle()), "Restore failed."); SDL_RaiseWindow(window.Handle());
    Require(WaitUntil([&] { return renderer.RenderFrame(ClearColor, quadItem, identity); }), "Presentation after restore failed.");

    // A second renderer/window proves device ownership validation without sharing an HWND.
    hollow::Window secondWindow(logger, config);
    hollow::D3D11Renderer secondRenderer(logger, secondWindow.Handle());
    auto foreignVertex = secondRenderer.CreateVertexBuffer(Triangle);
    auto foreignIndex = secondRenderer.CreateIndexBuffer(std::array<std::uint32_t, 3>{{0,1,2}});
    auto foreignMesh = secondRenderer.CreateMesh(std::move(foreignVertex), std::move(foreignIndex));
    std::array<hollow::RenderItem, 1> foreignItem{{{foreignMesh}}};
    RequireInvalidArgument([&] { (void)renderer.RenderFrame(ClearColor, foreignItem, identity); }, "Foreign RenderItem accepted.");
    auto foreignVertexForFactory = secondRenderer.CreateVertexBuffer(Triangle);
    auto foreignIndexForFactory = secondRenderer.CreateIndexBuffer(std::array<std::uint32_t, 3>{{0,1,2}});
    auto localVertex = renderer.CreateVertexBuffer(Triangle);
    RequireInvalidArgument([&] { (void)renderer.CreateMesh(std::move(foreignVertexForFactory)); }, "Foreign vertex buffer accepted.");
    RequireInvalidArgument([&] { (void)renderer.CreateMesh(std::move(localVertex), std::move(foreignIndexForFactory)); }, "Foreign index buffer accepted.");
}

} // namespace

int main(int argc, char* argv[]) {
    std::ostringstream log; hollow::Logger logger(log);
    try {
        const char* capturePath = nullptr;
        if (argc == 3 && std::string_view(argv[1]) == "--capture") capturePath = argv[2];
        else if (argc != 1) throw std::invalid_argument("Usage: HollowRendererSmoke [--capture output.ppm]");
        CheckRenderer(logger, capturePath);
        std::cout << "PASS: 0.05 renderer regressions, indexed/non-indexed rendering, moves, validation, depth, perspective, resize, visibility and lifecycle\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n' << log.str();
        return EXIT_FAILURE;
    }
}
