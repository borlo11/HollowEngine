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
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <type_traits>

namespace {
constexpr std::array<float, 4> ClearColor{0.18f, 0.28f, 0.38f, 1.0f};
constexpr std::array<hollow::ColoredVertex, 4> QuadVertices{{
    {{-0.35f, 0.35f, 0.5f}, {1, 1, 1, 1}}, {{0.35f, 0.35f, 0.5f}, {1, 1, 1, 1}},
    {{0.35f, -0.35f, 0.5f}, {1, 1, 1, 1}}, {{-0.35f, -0.35f, 0.5f}, {1, 1, 1, 1}}
}};
constexpr std::array<std::uint32_t, 6> QuadIndices{{0, 1, 2, 0, 2, 3}};
constexpr std::array<hollow::ColoredVertex, 3> Triangle{{
    hollow::ColoredVertex{{0, 0.5f, 0.5f}, {1, 0, 0, 1}},
    hollow::ColoredVertex{{0.5f, -0.5f, 0.5f}, {1, 0, 0, 1}},
    hollow::ColoredVertex{{-0.5f, -0.5f, 0.5f}, {1, 0, 0, 1}}
}};

template<class T> void Require(bool value, T message) { if (!value) throw std::runtime_error(message); }
template<class F> void Invalid(F&& f, const char* message) { try { f(); } catch (const std::invalid_argument&) { return; } throw std::runtime_error(message); }
std::array<int, 4> ClearPixels() { return {46, 71, 97, 255}; }
void Pixel(const hollow::CapturedFrame& frame, UINT x, UINT y, std::array<int, 4> expected, int tolerance, const char* label) {
    Require(x < frame.width && y < frame.height, "pixel outside capture");
    const auto offset = (static_cast<std::size_t>(y) * frame.width + x) * 4;
    for (int i = 0; i < 4; ++i) if (std::abs(int(frame.rgba[offset+i]) - expected[i]) > tolerance) {
        std::ostringstream message; message << label << " pixel mismatch"; throw std::runtime_error(message.str());
    }
}
void Pump() { SDL_Event event{}; while (SDL_PollEvent(&event)) {} }
template<class F = decltype([] {})> void Present(hollow::D3D11Renderer& renderer, std::span<const hollow::RenderItem> items, const hollow::FrameMatrices& frame, F&& check = F{}) {
    const Uint64 deadline = SDL_GetTicks() + 1000;
    bool presented = false;
    while (!(presented = renderer.RenderFrame(ClearColor, items, frame)) && SDL_GetTicks() < deadline) { Pump(); SDL_Delay(10); }
    Require(presented, "frame was not presented"); check();
}
hollow::CapturedFrame Capture(hollow::D3D11Renderer& renderer, std::span<const hollow::RenderItem> items, const hollow::FrameMatrices& frame) {
    Present(renderer, items, frame); return hollow::RendererTestAccess::Capture(renderer, ClearColor, items, frame);
}
DirectX::XMFLOAT4X4 Translation(float x, float y = 0, float z = 0) {
    DirectX::XMFLOAT4X4 result{}; DirectX::XMStoreFloat4x4(&result, DirectX::XMMatrixTranslation(x,y,z)); return result;
}
void WriteCapture(const hollow::CapturedFrame& frame, const char* path) {
    std::ofstream output(path, std::ios::binary); Require(output.good(), "cannot open capture");
    output << "P6\n" << frame.width << ' ' << frame.height << "\n255\n";
    for (std::size_t i=0; i<frame.rgba.size(); i+=4) output.write(reinterpret_cast<const char*>(&frame.rgba[i]), 3);
}
void CheckRenderer(hollow::Logger& logger, const char* capturePath) {
    static_assert(!std::is_copy_constructible_v<hollow::VertexBuffer>);
    static_assert(!std::is_copy_constructible_v<hollow::IndexBuffer>);
    static_assert(!std::is_copy_constructible_v<hollow::Mesh>);
    static_assert(!std::is_move_constructible_v<hollow::Mesh>);
    hollow::SdlContext sdl(logger); hollow::WindowConfig config; config.title = "Hollow Engine 0.06 renderer test"; config.width=800; config.height=600;
    hollow::Window window(logger, config); hollow::D3D11Renderer renderer(logger, window.Handle()); SDL_RaiseWindow(window.Handle());
    auto vertices = renderer.CreateVertexBuffer(QuadVertices); auto indices = renderer.CreateIndexBuffer(QuadIndices);
    Require(vertices.VertexCount()==4 && indices.IndexCount()==6, "buffer counts incorrect");
    Invalid([&]{ (void)renderer.CreateIndexBuffer({}); }, "empty index buffer accepted");
    Invalid([&]{ (void)renderer.CreateIndexBuffer(std::span<const std::uint32_t>(QuadIndices).first(4)); }, "invalid index count accepted");
    auto mesh = renderer.CreateMesh(std::move(vertices), std::move(indices)); Require(mesh->IsIndexed(), "mesh not indexed");
    auto incompleteVertices = renderer.CreateVertexBuffer(std::span<const hollow::ColoredVertex>(Triangle).first(2));
    Invalid([&]{ (void)renderer.CreateMesh(std::move(incompleteVertices)); }, "incomplete non-indexed mesh accepted");
    auto shared = mesh; mesh.reset();
    std::array<hollow::RenderItem, 2> items{{{shared, Translation(-0.55f)}, {shared, Translation(0.55f)}}}; hollow::FrameMatrices identity{};
    auto frame = Capture(renderer, items, identity); Pixel(frame, 315, 300, {255,255,255,255}, 8, "left indexed quad"); Pixel(frame, 485,300,{255,255,255,255},8,"right indexed quad"); Pixel(frame,400,300,ClearPixels(),2,"between indexed quads");
    std::swap(items[0].world, items[1].world); auto swapped=Capture(renderer, items, identity); Pixel(swapped,315,300,{255,255,255,255},8,"swapped quad");
    auto nonIndexedBuffer = renderer.CreateVertexBuffer(Triangle); auto nonIndexed = renderer.CreateMesh(std::move(nonIndexedBuffer));
    std::array<hollow::RenderItem,2> mixed{{{shared, Translation(-0.55f)}, {nonIndexed, Translation(0.55f)}}}; Capture(renderer,mixed,identity);
    std::swap(mixed[0],mixed[1]); Capture(renderer,mixed,identity);
    std::array<hollow::RenderItem,1> emptyItem{}; Invalid([&]{ (void)renderer.RenderFrame(ClearColor, emptyItem, identity); }, "null mesh item accepted");
    auto clear = Capture(renderer, {}, identity); Pixel(clear,400,300,ClearPixels(),2,"empty clear");
    auto nearV=renderer.CreateVertexBuffer(Triangle); auto farV=renderer.CreateVertexBuffer(Triangle); auto nearM=renderer.CreateMesh(std::move(nearV)); auto farM=renderer.CreateMesh(std::move(farV));
    std::array<hollow::RenderItem,2> depth{{{farM, Translation(0,0,0.3f)}, {nearM, Translation(0,0,0.1f)}}}; auto depthFrame=Capture(renderer,depth,identity); Require(depthFrame.rgba[(300*800+400)*4] > 200, "depth center not visible");
    auto movedV=renderer.CreateVertexBuffer(Triangle); auto movedI=renderer.CreateIndexBuffer(std::array<std::uint32_t,3>{{0,1,2}}); auto movedMesh=renderer.CreateMesh(std::move(movedV),std::move(movedI)); auto handle=movedMesh; movedMesh.reset(); Capture(renderer,std::array<hollow::RenderItem,1>{{{handle, {}}}},identity);
    Invalid([&]{ auto incomplete = renderer.CreateVertexBuffer(std::span<const hollow::ColoredVertex>(Triangle).first(2)); (void)renderer.CreateMesh(std::move(incomplete)); }, "incomplete non-indexed mesh accepted");
    auto four=renderer.CreateVertexBuffer(QuadVertices); auto badIndices=renderer.CreateIndexBuffer(std::array<std::uint32_t,6>{{0,1,4,0,1,2}}); Invalid([&]{ (void)renderer.CreateMesh(std::move(four),std::move(badIndices)); }, "out of range mesh accepted");
    for (auto size : {std::array<int,2>{640,480},std::array<int,2>{1024,576},std::array<int,2>{800,600},std::array<int,2>{640,480}}) { Require(SDL_SetWindowSize(window.Handle(),size[0],size[1]),"resize failed"); SDL_Delay(40); auto resized=Capture(renderer,items,identity); Require(resized.width==UINT(size[0])&&resized.height==UINT(size[1]),"resize dimensions wrong"); }
    auto cubeV=renderer.CreateVertexBuffer(hollow::game::CubeVertices); auto cubeI=renderer.CreateIndexBuffer(hollow::game::CubeIndices); auto cube=renderer.CreateMesh(std::move(cubeV),std::move(cubeI)); std::array<hollow::RenderItem,1> cubeItem{{{cube, {}}}}; auto cubeFrame=Capture(renderer,cubeItem,identity); if(capturePath) WriteCapture(cubeFrame,capturePath);
    Require(SDL_HideWindow(window.Handle()),"hide failed"); SDL_Delay(20); Require(!renderer.RenderFrame(ClearColor,items,identity),"hidden presented"); Require(SDL_ShowWindow(window.Handle()),"show failed"); SDL_RaiseWindow(window.Handle()); Capture(renderer,items,identity);
}
}
int main(int argc, char* argv[]) {
    std::ostringstream output; hollow::Logger actual(output); try { const char* capture=nullptr; if(argc==3&&std::string_view(argv[1])=="--capture") capture=argv[2]; else if(argc!=1) throw std::invalid_argument("usage"); CheckRenderer(actual,capture); std::cout<<"PASS: indexed/non-indexed meshes, moves, item validation, shared meshes, depth, resize, clear and GPU readback\n"; return EXIT_SUCCESS; } catch(const std::exception& error) { std::cerr<<"FAIL: "<<error.what()<<'\n'; return EXIT_FAILURE; }
}
