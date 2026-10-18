// GPU tests of the static mesh pipeline. OBJ/MTL models are written to (or taken from) real files,
// loaded by the AssetManager, uploaded to Direct3D 11 and drawn through the production path; the
// pixels read back from the render target are compared with expectations computed on the CPU
// without the code under test: a hand-built reference quad, projected face centres, the independent
// lighting oracle (LightingOracle.h) and the pixel footprint of an exact quad.
//
// What these tests add to HollowMeshTests (which covers parsing, triangulation, normals, vertex
// sharing and error handling without a GPU) is everything that only shows on screen: handedness
// and winding after the OBJ -> engine conversion, the vertical texture flip, normals in lighting,
// Kd/map_Kd in the color pipeline, 32-bit indices, sharing and release of GPU resources, and the
// visible fallbacks for broken assets.

#include "Engine/Assets/AssetManager.h"
#include "Engine/Assets/AssetResolver.h"
#include "Engine/Assets/MeshData.h"
#include "Engine/Renderer/Model.h"

#include "GpuTestSupport.h"
#include "LightingOracle.h"
#include "TestFiles.h"

#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace hollow;
using namespace hollow::test;
namespace orc = hollow::test::oracle;

namespace {

constexpr TextureSampling kPointClamp{TextureFilter::Point, TextureAddress::Clamp};
// Point sampling makes the texel behind every pixel exact; the model's own sampler is the only
// thing these options change.
const ModelOptions kExactTexels{SpecularParams{}, kPointClamp};
constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();

const DirectX::XMFLOAT4X4 kIdentity{
    1.0f, 0.0f, 0.0f, 0.0f,
    0.0f, 1.0f, 0.0f, 0.0f,
    0.0f, 0.0f, 1.0f, 0.0f,
    0.0f, 0.0f, 0.0f, 1.0f};

RenderItem Item(const MeshHandle& mesh, const MaterialHandle& material = {}) {
    RenderItem item;
    item.mesh = mesh;
    item.material = material;
    return item;
}

// An AssetManager with its own log, rooted at `root` (default: the Assets/ folder next to the test).
class Harness {
public:
    explicit Harness(const std::filesystem::path& root)
        : logger_(log_), manager_(logger_, Gpu().Renderer(), MakeResolver(root)) {}
    Harness() : Harness(TestAssetsDirectory()) {}

    [[nodiscard]] AssetManager& Manager() noexcept { return manager_; }
    [[nodiscard]] std::string Log() const { return log_.str(); }

private:
    static std::optional<AssetResolver> MakeResolver(const std::filesystem::path& root) {
        auto resolver = AssetResolver::Create(root);
        return std::move(RequireValue(resolver));
    }

    std::ostringstream log_;
    Logger logger_;
    AssetManager manager_;
};

// A temporary asset root that a test fills with the files it needs.
class ScratchRoot {
public:
    ScratchRoot() : harness_(temp_.Path()) {}

    void Add(const std::string& relative, std::string_view text) const { temp_.Write(relative, text); }
    void AddBytes(const std::string& relative, std::span<const std::uint8_t> bytes) const { temp_.Write(relative, bytes); }
    void AddCopyOf(const std::string& relative, const std::filesystem::path& source) const {
        temp_.Write(relative, ReadAllBytes(source));
    }
    [[nodiscard]] AssetManager& Manager() noexcept { return harness_.Manager(); }
    [[nodiscard]] std::string Log() const { return harness_.Log(); }

private:
    TempDirectory temp_;
    Harness harness_;
};

std::size_t CountOccurrences(const std::string& text, const std::string& needle) {
    std::size_t count = 0;
    for (std::size_t at = text.find(needle); at != std::string::npos; at = text.find(needle, at + needle.size())) {
        ++count;
    }
    return count;
}

bool Contains(const std::string& text, const std::string& needle) {
    return text.find(needle) != std::string::npos;
}

std::string Number(double value) {
    char buffer[40];
    const int length = std::snprintf(buffer, sizeof buffer, "%.9g", value);
    return std::string(buffer, static_cast<std::size_t>(std::max(length, 0)));
}

// ---- drawing and pixel statistics -------------------------------------------------------------

CapturedFrame DrawModel(const ModelHandle& model, const FrameMatrices& frame = {},
        const FrameLighting& lighting = {}, const DirectX::XMFLOAT4X4& world = kIdentity) {
    std::vector<RenderItem> items;
    model->AppendRenderItems(world, items);
    return Gpu().Capture(items, frame, lighting);
}

Rgba PixelByIndex(const CapturedFrame& frame, std::size_t pixel) {
    const std::size_t offset = pixel * 4;
    return {frame.rgba[offset], frame.rgba[offset + 1], frame.rgba[offset + 2], frame.rgba[offset + 3]};
}

std::size_t PixelCount(const CapturedFrame& frame) {
    return static_cast<std::size_t>(frame.width) * frame.height;
}

bool IsClear(const Rgba& pixel) { return Matches(pixel, kClearPixel, 1); }

std::size_t CountPixels(const CapturedFrame& frame, const Rgba& color, int tolerance) {
    std::size_t count = 0;
    for (std::size_t i = 0; i < PixelCount(frame); ++i) {
        count += Matches(PixelByIndex(frame, i), color, tolerance) ? 1u : 0u;
    }
    return count;
}

std::size_t CountNotClear(const CapturedFrame& frame) {
    std::size_t count = 0;
    for (std::size_t i = 0; i < PixelCount(frame); ++i) {
        count += IsClear(PixelByIndex(frame, i)) ? 0u : 1u;
    }
    return count;
}

// The uvtest texture is 64 x 64 texels.
constexpr int kUvTestTexels = 64;

// True when a texture coordinate lies, up to rounding noise, exactly on the border between two
// texels along either axis. Point sampling may pick either neighbour there: it depends on the last
// bit of the interpolated coordinate, which differs between triangulations and between rasterizers.
bool SamplesOnTexelBorder(const Uv& uv, int texels) {
    const auto onBorder = [texels](double coordinate) {
        const double scaled = coordinate * texels;
        return std::abs(scaled - std::round(scaled)) < 0.005;
    };
    return onBorder(uv.u) || onBorder(uv.v);
}

// Every pixel inside `rect` has `color`, every pixel outside is the clear color.
void RequireOnlyRectangle(const CapturedFrame& frame, const PixelRect& rect, const Rgba& color,
        int tolerance, const std::string& label) {
    std::size_t inside = 0;
    for (UINT y = 0; y < frame.height; ++y) {
        for (UINT x = 0; x < frame.width; ++x) {
            const Rgba pixel = PixelAt(frame, x, y);
            const bool in = x >= rect.x0 && x < rect.x1 && y >= rect.y0 && y < rect.y1;
            if (in ? !Matches(pixel, color, tolerance) : !IsClear(pixel)) {
                throw TestFailure(label + ": pixel (" + std::to_string(x) + "," + std::to_string(y) + ") is "
                    + Describe(pixel) + ", expected " + (in ? Describe(color) : Describe(kClearPixel)));
            }
            inside += in ? 1u : 0u;
        }
    }
    RequireEqual(inside, static_cast<std::size_t>(rect.Width()) * rect.Height(), label + ": the footprint was fully checked");
}

void RequireClearAt(const CapturedFrame& frame, UINT x, UINT y, const std::string& label) {
    RequirePixel(frame, x, y, kClearPixel, 1, label);
}

void RequireCoveredAt(const CapturedFrame& frame, UINT x, UINT y, const std::string& label) {
    const Rgba pixel = PixelAt(frame, x, y);
    Require(!IsClear(pixel), label + ": pixel (" + std::to_string(x) + "," + std::to_string(y)
        + ") is still the clear color but should belong to the model");
}

// Mean color (0..255) and standard deviation of the red channel over a square window.
struct WindowStats {
    std::array<double, 3> mean{};
    double redDeviation = 0.0;
    std::size_t clearPixels = 0;
    std::size_t magentaPixels = 0;
};

WindowStats MeasureWindow(const CapturedFrame& frame, UINT centerX, UINT centerY, UINT halfSize) {
    WindowStats stats;
    double redSquares = 0.0;
    std::size_t count = 0;
    for (UINT y = centerY - halfSize; y <= centerY + halfSize; ++y) {
        for (UINT x = centerX - halfSize; x <= centerX + halfSize; ++x) {
            const Rgba pixel = PixelAt(frame, x, y);
            for (std::size_t c = 0; c < 3; ++c) {
                stats.mean[c] += pixel[c];
            }
            redSquares += static_cast<double>(pixel[0]) * pixel[0];
            stats.clearPixels += IsClear(pixel) ? 1u : 0u;
            stats.magentaPixels += (pixel[0] > 200 && pixel[2] > 200 && pixel[1] < 60) ? 1u : 0u;
            ++count;
        }
    }
    for (double& channel : stats.mean) {
        channel /= static_cast<double>(count);
    }
    const double variance = redSquares / static_cast<double>(count) - stats.mean[0] * stats.mean[0];
    stats.redDeviation = std::sqrt(std::max(variance, 0.0));
    return stats;
}

// ---- cameras and projection -------------------------------------------------------------------

FrameMatrices PerspectiveFrame(const DirectX::XMFLOAT3& eye, const DirectX::XMFLOAT3& target) {
    using namespace DirectX;
    FrameMatrices frame;
    // XMVectorSet, not XMLoadFloat3: DirectXMath's XMLoadFloat3 reads x and y together through a
    // double pointer, which GCC's strict aliasing may order before the stores that filled `eye`
    // (a Release-only wrong view matrix seen in the MinGW cross build; MSVC does not do this).
    XMStoreFloat4x4(&frame.view, XMMatrixLookAtLH(XMVectorSet(eye.x, eye.y, eye.z, 1.0f),
        XMVectorSet(target.x, target.y, target.z, 1.0f), XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f)));
    XMStoreFloat4x4(&frame.projection, XMMatrixPerspectiveFovLH(XM_PI / 3.0f,
        static_cast<float>(kTargetWidth) / static_cast<float>(kTargetHeight), 0.1f, 100.0f));
    return frame;
}

struct ScreenPoint {
    double x;
    double y;
};

// Where a world point lands on the 800x600 target (pixel units, fractional).
ScreenPoint ProjectToScreen(const FrameMatrices& frame, const orc::Vec3& world) {
    using namespace DirectX;
    const XMVECTOR clip = XMVector3TransformCoord(
        XMVectorSet(static_cast<float>(world.x), static_cast<float>(world.y), static_cast<float>(world.z), 1.0f),
        XMLoadFloat4x4(&frame.view) * XMLoadFloat4x4(&frame.projection));
    const float x = XMVectorGetX(clip);
    const float y = XMVectorGetY(clip);
    const float z = XMVectorGetZ(clip);
    Require(std::abs(x) < 1.0f && std::abs(y) < 1.0f && z > 0.0f && z < 1.0f, "a probe point lies inside the view");
    return {(static_cast<double>(x) + 1.0) * 0.5 * static_cast<double>(kTargetWidth),
        (1.0 - static_cast<double>(y)) * 0.5 * static_cast<double>(kTargetHeight)};
}

struct PixelPos {
    UINT x;
    UINT y;
};

PixelPos ProjectToPixel(const FrameMatrices& frame, const orc::Vec3& world) {
    const ScreenPoint point = ProjectToScreen(frame, world);
    return {static_cast<UINT>(point.x), static_cast<UINT>(point.y)};
}

orc::Vec3 TransformPoint(const DirectX::XMFLOAT4X4& world, const orc::Vec3& point) {
    using namespace DirectX;
    const XMVECTOR transformed = XMVector3Transform(
        XMVectorSet(static_cast<float>(point.x), static_cast<float>(point.y), static_cast<float>(point.z), 1.0f),
        XMLoadFloat4x4(&world));
    return {XMVectorGetX(transformed), XMVectorGetY(transformed), XMVectorGetZ(transformed)};
}

orc::Vec3 Axis(int index) {
    return {index == 0 ? 1.0 : 0.0, index == 1 ? 1.0 : 0.0, index == 2 ? 1.0 : 0.0};
}

Rgba ToRgba(const orc::Vec3& displayColor, int alpha = 255) {
    const auto bytes = orc::To8Bit(displayColor);
    return {bytes[0], bytes[1], bytes[2], alpha};
}

// The pixel an unlit, untextured surface of diffuse color `kd` (sRGB) must show.
Rgba FlatColor(const std::array<float, 3>& kd) {
    return {static_cast<int>(std::lround(static_cast<double>(kd[0]) * 255.0)),
        static_cast<int>(std::lround(static_cast<double>(kd[1]) * 255.0)),
        static_cast<int>(std::lround(static_cast<double>(kd[2]) * 255.0)), 255};
}

// World position of a pixel under identity matrices (the projection is the identity, so the
// "world" is normalized device coordinates) at depth `depth`.
orc::Vec3 WorldAtPixel(UINT x, UINT y, double depth) {
    return {(static_cast<double>(x) + 0.5) / 400.0 - 1.0, 1.0 - (static_cast<double>(y) + 0.5) / 300.0, depth};
}

// ---- OBJ and MTL sources ----------------------------------------------------------------------

constexpr std::string_view kQuadMaterials =
    "# Materials shared by the quad models of these tests.\n"
    "newmtl uvtest\nKd 1 1 1\nmap_Kd ../Textures/uvtest.png\n\n"
    "newmtl flat\nKd 0.2 0.4 0.6\n\n"
    "newmtl half_textured\nKd 0.5 0.5 0.5\nmap_Kd ../Textures/uvtest.png\n\n"
    "newmtl orange_textured\nKd 1.0 0.5 0.25\nmap_Kd ../Textures/uvtest.png\n\n"
    "newmtl grey\nKd 0.5 0.5 0.5\n";

// A square of side 1 at z = -0.5 in the OBJ's right-handed space, counter-clockwise seen from +Z.
// The engine negates Z, so it lands at the depth 0.5 of the hand-built Quad, facing the viewer
// at the origin, and covers the pixels [200, 600) x [150, 450) under identity matrices.
std::string QuadObj(std::string_view material, bool withTextureCoordinates = true,
        std::string_view library = "materials.mtl") {
    std::string text = "mtllib ";
    text += library;
    text += "\no quad\n"
            "v -0.5 -0.5 -0.5\nv 0.5 -0.5 -0.5\nv 0.5 0.5 -0.5\nv -0.5 0.5 -0.5\n";
    if (withTextureCoordinates) {
        text += "vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\n";
    }
    text += "vn 0 0 1\nusemtl ";
    text += material;
    text += withTextureCoordinates ? "\nf 1/1/1 2/2/1 3/3/1 4/4/1\n" : "\nf 1//1 2//1 3//1 4//1\n";
    return text;
}

// A unit cube with one object, one material and one color per face. Corners and normals are in
// the OBJ's right-handed space; `normal` and `center` are the same face in the engine's space
// (z negated), which is what the camera and the lighting oracle work with.
struct CubeFace {
    const char* name;
    const char* corners;          // "f" corner list, counter-clockwise seen from outside
    std::array<float, 3> kd;
    orc::Vec3 normal;
    orc::Vec3 center;
};

const std::array<CubeFace, 6> kCubeFaces{{
    {"px", "2//1 3//1 7//1 6//1", {0.9f, 0.1f, 0.1f}, {1, 0, 0}, {0.5, 0, 0}},
    {"nx", "5//2 8//2 4//2 1//2", {0.1f, 0.8f, 0.8f}, {-1, 0, 0}, {-0.5, 0, 0}},
    {"py", "4//3 8//3 7//3 3//3", {0.1f, 0.8f, 0.1f}, {0, 1, 0}, {0, 0.5, 0}},
    {"ny", "1//4 2//4 6//4 5//4", {0.8f, 0.1f, 0.8f}, {0, -1, 0}, {0, -0.5, 0}},
    {"pz", "5//5 6//5 7//5 8//5", {0.15f, 0.25f, 0.9f}, {0, 0, -1}, {0, 0, -0.5}},
    {"nz", "2//6 1//6 4//6 3//6", {0.9f, 0.85f, 0.1f}, {0, 0, 1}, {0, 0, 0.5}},
}};

std::string CubeObj() {
    std::string text = "mtllib cube.mtl\n"
        "v -0.5 -0.5 -0.5\nv 0.5 -0.5 -0.5\nv 0.5 0.5 -0.5\nv -0.5 0.5 -0.5\n"
        "v -0.5 -0.5 0.5\nv 0.5 -0.5 0.5\nv 0.5 0.5 0.5\nv -0.5 0.5 0.5\n"
        "vn 1 0 0\nvn -1 0 0\nvn 0 1 0\nvn 0 -1 0\nvn 0 0 1\nvn 0 0 -1\n";
    for (const CubeFace& face : kCubeFaces) {
        text += std::string("o ") + face.name + "\nusemtl " + face.name + "\nf " + face.corners + "\n";
    }
    return text;
}

std::string CubeMtl() {
    std::string text;
    for (const CubeFace& face : kCubeFaces) {
        text += std::string("newmtl ") + face.name + "\nKd " + Number(face.kd[0]) + " " + Number(face.kd[1])
            + " " + Number(face.kd[2]) + "\n\n";
    }
    return text;
}

ModelHandle LoadCube(ScratchRoot& root, const ModelOptions& options = {}) {
    root.Add("Models/cube.obj", CubeObj());
    root.Add("Models/cube.mtl", CubeMtl());
    return RequireValue(root.Manager().LoadModel("Models/cube.obj", options));
}

// Area of a face's outline on the screen (shoelace formula over the four projected corners).
double ProjectedFaceArea(const FrameMatrices& frame, const CubeFace& face) {
    int axis = 0;
    if (std::abs(face.normal.y) > 0.5) {
        axis = 1;
    } else if (std::abs(face.normal.z) > 0.5) {
        axis = 2;
    }
    const orc::Vec3 a = Axis((axis + 1) % 3);
    const orc::Vec3 b = Axis((axis + 2) % 3);
    const std::array<orc::Vec3, 4> corners{{
        face.center + a * -0.5 + b * -0.5, face.center + a * 0.5 + b * -0.5,
        face.center + a * 0.5 + b * 0.5, face.center + a * -0.5 + b * 0.5}};
    std::array<ScreenPoint, 4> screen{};
    for (std::size_t i = 0; i < 4; ++i) {
        screen[i] = ProjectToScreen(frame, corners[i]);
    }
    double twiceArea = 0.0;
    for (std::size_t i = 0; i < 4; ++i) {
        const ScreenPoint& p = screen[i];
        const ScreenPoint& q = screen[(i + 1) % 4];
        twiceArea += p.x * q.y - q.x * p.y;
    }
    return std::abs(twiceArea) * 0.5;
}

// A flat, regular grid of `cells` x `cells` quads filling x, y in [-0.5, 0.5] at z = -0.5 (OBJ
// space), written as one quad statement per cell with a shared normal.
std::string GridObj(int cells) {
    const auto side = static_cast<std::size_t>(cells);
    std::string text;
    text.reserve((side + 1) * (side + 1) * 28 + side * side * 36 + 64);
    text += "mtllib grid.mtl\no grid\n";
    char line[96];
    for (int j = 0; j <= cells; ++j) {
        for (int i = 0; i <= cells; ++i) {
            const double x = -0.5 + static_cast<double>(i) / static_cast<double>(cells);
            const double y = -0.5 + static_cast<double>(j) / static_cast<double>(cells);
            const int length = std::snprintf(line, sizeof line, "v %.9g %.9g -0.5\n", x, y);
            text.append(line, static_cast<std::size_t>(length));
        }
    }
    text += "vn 0 0 1\nusemtl grid\n";
    for (int j = 0; j < cells; ++j) {
        for (int i = 0; i < cells; ++i) {
            const int a = j * (cells + 1) + i + 1;
            const int length = std::snprintf(line, sizeof line, "f %d//1 %d//1 %d//1 %d//1\n",
                a, a + 1, a + cells + 2, a + cells + 1);
            text.append(line, static_cast<std::size_t>(length));
        }
    }
    return text;
}

// The highlight of a quad with normal (0, 0, -1) seen from the origin peaks where the half vector
// equals the normal, i.e. where the light is the mirror image of the view vector. Returns the
// direction in which such a light travels for a peak at `peak` (relative to the camera).
orc::Vec3 MirrorLightTravel(const orc::Vec3& peak) {
    const orc::Vec3 normal{0.0, 0.0, -1.0};
    const orc::Vec3 toViewer = orc::Normalize(peak * -1.0);
    const orc::Vec3 toLight = normal * (2.0 * orc::Dot(normal, toViewer)) - toViewer;
    return toLight * -1.0;
}

void RequireRejectedMesh(D3D11Renderer& renderer, const MeshData& mesh, const std::string& needle,
        const std::string& label) {
    try {
        (void)renderer.CreateMesh(mesh);
    } catch (const std::invalid_argument& error) {
        Require(Contains(error.what(), needle), label + ": the message names the problem ('" + needle
            + "'), got: " + error.what());
        return;
    }
    throw TestFailure(label + ": CreateMesh accepted invalid mesh data");
}

void RequireModelRejected(const Result<ModelHandle>& result, const std::string& fileName,
        const std::string& label) {
    Require(!result.HasValue(), label + ": must be rejected");
    const Error& error = result.GetError();
    Require(error.code == ErrorCode::CorruptData || error.code == ErrorCode::OutOfRange
            || error.code == ErrorCode::Unsupported || error.code == ErrorCode::ResourceLimit
            || error.code == ErrorCode::IoError,
        label + ": wrong error category: " + error.Describe());
    Require(Contains(error.message, fileName), label + ": the error names the file: " + error.Describe());
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Orientation, texture coordinates and material colors on a single quad
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(Quad_ObjWithTextureRendersLikeTheHandBuiltQuad) {
    ScratchRoot root;
    root.AddCopyOf("Textures/uvtest.png", TestAssetsDirectory() / "Textures/hollow_uvtest.png");
    root.Add("Models/materials.mtl", kQuadMaterials);
    root.Add("Models/quad.obj", QuadObj("uvtest"));

    const ModelHandle model = RequireValue(root.Manager().LoadModel("Models/quad.obj", kExactTexels));
    RequireEqual(model->Parts().size(), std::size_t{1}, "an OBJ with one object has one part");
    const ModelPart& part = model->Parts()[0];
    Require(part.mesh->IsIndexed(), "imported meshes are indexed");
    RequireEqual(part.mesh->VertexCount(), 4u, "a quad shares its four corners");
    RequireEqual(part.mesh->IndexCount(), 6u, "two triangles");
    Require(part.material->HasTexture(), "map_Kd gives the material its texture");
    Require(part.material->Sampling().filter == TextureFilter::Point
            && part.material->Sampling().address == TextureAddress::Clamp,
        "the sampler of the options reaches the material");

    const CapturedFrame fromModel = DrawModel(model);

    // The same picture built by hand: the engine's own quad, the same texture, the same sampler.
    const TextureHandle texture = RequireValue(root.Manager().LoadTexture("Textures/uvtest.png"));
    Require(part.material->AlbedoTexture() == texture, "the model uses the texture of the shared cache");
    const MaterialHandle material = Gpu().Renderer().CreateMaterial({1.0f, 1.0f, 1.0f, 1.0f}, texture, kPointClamp);
    const std::array<RenderItem, 1> reference{{Item(MakeQuadMesh(Gpu().Renderer(), Quad{}), material)}};
    const CapturedFrame handBuilt = Gpu().Capture(reference);

    // Both quads must show the same picture, pixel for pixel, except where the texture lookup is
    // ambiguous. The two are triangulated differently (the importer's fan starts at the bottom-left
    // corner, the hand-built quad at the top-left one), so a rasterizer interpolates the texture
    // coordinate with different last-bit rounding. A pixel whose center samples exactly on the
    // border between two texels may therefore pick either of them. Real hardware does: the top row
    // of the alpha-128 patch (v = 56 / 64, exactly on a pixel center) came out differently on a
    // GeForce GTX 1080 Ti, while a software rasterizer happened to agree. Only such pixels are
    // skipped; everything else, including every pixel outside the quad, must be identical.
    Require(fromModel.width == handBuilt.width && fromModel.height == handBuilt.height, "frames of the same size");
    const PixelRect footprint = FootprintOf(Quad{});
    std::size_t ambiguous = 0;
    std::size_t different = 0;
    for (UINT y = 0; y < fromModel.height; ++y) {
        for (UINT x = 0; x < fromModel.width; ++x) {
            const bool inside = x >= footprint.x0 && x < footprint.x1 && y >= footprint.y0 && y < footprint.y1;
            if (inside && SamplesOnTexelBorder(UvAtPixel(Quad{}, footprint, x, y), kUvTestTexels)) {
                ++ambiguous;
                continue;
            }
            different += Matches(PixelAt(fromModel, x, y), PixelAt(handBuilt, x, y), 0) ? 0u : 1u;
        }
    }
    RequireEqual(different, std::size_t{0}, "the imported quad draws the pixels of the hand-built one");
    // The exception is narrow and known from the geometry alone: 400 x 300 pixels over 64 x 64
    // texels put a pixel center exactly on a texel border in 4 rows (y = 187, 262, 337, 412) and
    // 16 columns, 4 * 400 + 16 * 300 - 4 * 16 = 6336 pixels of 120000, so it cannot hide a mismatch.
    RequireEqual(ambiguous, std::size_t{6336}, "pixels skipped because their texture lookup is ambiguous");

    // Absolute anchors, so that "both are wrong in the same way" cannot pass: the image is upright
    // (red top-left, green top-right, blue bottom-left, yellow bottom-right) and unmirrored.
    RequirePixel(fromModel, 300, 225, {255, 0, 0, 255}, 1, "red quadrant is top-left");
    RequirePixel(fromModel, 500, 225, {0, 255, 0, 255}, 1, "green quadrant is top-right");
    RequirePixel(fromModel, 300, 375, {0, 0, 255, 255}, 1, "blue quadrant is bottom-left");
    RequirePixel(fromModel, 440, 330, {255, 255, 0, 255}, 1, "yellow quadrant is bottom-right");
    RequirePixel(fromModel, 250, 187, {255, 255, 255, 255}, 1, "the white marker sits in the top-left corner");
    RequirePixel(fromModel, 588, 441, {255, 255, 0, 128}, 1, "the alpha-128 patch is in the bottom-right corner");
    RequirePixel(fromModel, 100, 100, kClearPixel, 1, "outside the quad");
    RequirePixel(fromModel, 600, 300, kClearPixel, 1, "just right of the quad");
    RequirePixel(fromModel, 199, 300, kClearPixel, 1, "just left of the quad");
}

HOLLOW_TEST(Quad_DiffuseColorAndTextureMultiplyInLinearLight) {
    ScratchRoot root;
    root.AddCopyOf("Textures/uvtest.png", TestAssetsDirectory() / "Textures/hollow_uvtest.png");
    root.Add("Models/materials.mtl", kQuadMaterials);
    root.Add("Models/flat.obj", QuadObj("flat", false));
    root.Add("Models/half.obj", QuadObj("half_textured"));
    root.Add("Models/orange.obj", QuadObj("orange_textured"));

    // Kd alone: authored sRGB values come back unchanged on every pixel of the quad.
    const ModelHandle flat = RequireValue(root.Manager().LoadModel("Models/flat.obj"));
    Require(!flat->Parts()[0].material->HasTexture(), "no map_Kd, no texture");
    RequireOnlyRectangle(DrawModel(flat), FootprintOf(Quad{}), {51, 102, 153, 255}, 1, "Kd 0.2 0.4 0.6");

    // Kd * texture, multiplied in linear light: 0.5 (sRGB) of a fully saturated texel is 0.2140
    // linear, which encodes back to sRGB 128.
    const ModelHandle half = RequireValue(root.Manager().LoadModel("Models/half.obj", kExactTexels));
    const CapturedFrame halved = DrawModel(half);
    RequirePixel(halved, 300, 225, {128, 0, 0, 255}, 1, "Kd 0.5 on the red quadrant");
    RequirePixel(halved, 500, 225, {0, 128, 0, 255}, 1, "Kd 0.5 on the green quadrant");
    RequirePixel(halved, 300, 375, {0, 0, 128, 255}, 1, "Kd 0.5 on the blue quadrant");
    RequirePixel(halved, 440, 330, {128, 128, 0, 255}, 1, "Kd 0.5 on the yellow quadrant");
    RequirePixel(halved, 250, 187, {128, 128, 128, 255}, 1, "Kd 0.5 on the white marker");

    const ModelHandle orange = RequireValue(root.Manager().LoadModel("Models/orange.obj", kExactTexels));
    RequirePixel(DrawModel(orange), 250, 187, {255, 128, 64, 255}, 1, "Kd 1.0 0.5 0.25 on the white marker");
    RequirePixel(DrawModel(orange), 300, 225, {255, 0, 0, 255}, 1, "Kd 1.0 leaves a red texel red, the other channels stay zero");

    RequireEqual(root.Manager().LiveTextureCount(), std::size_t{1}, "three materials share one texture");
}

// ---------------------------------------------------------------------------------------------
// A cube under perspective: winding, handedness, normals and parts
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(Cube_FacesKeepTheirColorsUnderPerspective) {
    ScratchRoot root;
    const ModelHandle model = LoadCube(root);
    RequireEqual(model->Parts().size(), std::size_t{6}, "one part per object");
    for (std::size_t i = 0; i < model->Parts().size(); ++i) {
        const ModelPart& part = model->Parts()[i];
        const CubeFace& face = kCubeFaces[i];
        RequireEqual(part.name, std::string(face.name), "parts keep the order of the file");
        RequireEqual(part.mesh->VertexCount(), 4u, "four vertices per face");
        RequireEqual(part.mesh->IndexCount(), 6u, "two triangles per face");
        RequireNear(part.material->BaseColor().x, face.kd[0], 1e-6, std::string(face.name) + ": Kd red");
        RequireNear(part.material->BaseColor().y, face.kd[1], 1e-6, std::string(face.name) + ": Kd green");
        RequireNear(part.material->BaseColor().z, face.kd[2], 1e-6, std::string(face.name) + ": Kd blue");
        RequireNear(part.material->BaseColor().w, 1.0, 1e-6, std::string(face.name) + ": opaque");
    }

    // The camera sits at engine (3, 2, -3), i.e. in front of the +X, +Y and -Z faces of the cube;
    // OBJ's +Z face (the blue one) is the engine's -Z face.
    const orc::Vec3 eye{3.0, 2.0, -3.0};
    const FrameMatrices frame = PerspectiveFrame({3.0f, 2.0f, -3.0f}, {0.0f, 0.0f, 0.0f});
    const CapturedFrame captured = DrawModel(model, frame);

    std::vector<Rgba> shown;
    std::size_t visible = 0;
    for (const CubeFace& face : kCubeFaces) {
        const std::string name = face.name;
        const Rgba color = FlatColor(face.kd);
        const bool facesTheCamera = orc::Dot(face.normal, eye - face.center) > 0.0;
        const std::size_t pixels = CountPixels(captured, color, 3);
        if (facesTheCamera) {
            ++visible;
            shown.push_back(color);
            const PixelPos at = ProjectToPixel(frame, face.center);
            RequirePixel(captured, at.x, at.y, color, 2, name + " face (facing the camera), centre");
            // The face covers the area its four projected corners enclose (a one pixel wide
            // tolerance along the outline), nothing less - a missing triangle would halve it.
            const double expected = ProjectedFaceArea(frame, face);
            RequireNear(static_cast<double>(pixels), expected, 0.04 * expected + 40.0,
                name + " face: covered pixels versus its projected outline");
        } else {
            RequireEqual(pixels, std::size_t{0}, name + " face (turned away): culled, nothing of it is visible");
        }
    }
    RequireEqual(visible, std::size_t{3}, "three faces face the camera");

    std::size_t stray = 0;
    for (std::size_t i = 0; i < PixelCount(captured); ++i) {
        const Rgba pixel = PixelByIndex(captured, i);
        bool known = IsClear(pixel);
        for (const Rgba& color : shown) {
            known = known || Matches(pixel, color, 2);
        }
        stray += known ? 0u : 1u;
    }
    RequireEqual(stray, std::size_t{0}, "every pixel is the clear color or one of the three visible faces");
}

HOLLOW_TEST(Cube_ImportedNormalsLightTheRightFaces) {
    ScratchRoot root;
    const ModelHandle model = LoadCube(root);
    const orc::Vec3 eye{3.0, 2.0, -3.0};
    const FrameMatrices frame = PerspectiveFrame({3.0f, 2.0f, -3.0f}, {0.0f, 0.0f, 0.0f});

    // A weak ambient light and one directional light that travels toward (-0.5, -0.8, 0.6): it
    // reaches the engine's +X, +Y and -Z faces with different strengths, so a flipped, swapped or
    // untransformed normal changes the result of at least one face.
    FrameLighting lighting;
    lighting.ambientColor = {1.0f, 1.0f, 1.0f};
    lighting.ambientIntensity = 0.2f;
    lighting.directionalLights[0] = DirectionalLight{{-0.5f, -0.8f, 0.6f}, {1.0f, 1.0f, 1.0f}, 0.8f};
    lighting.directionalLightCount = 1;
    orc::Scene scene;
    scene.ambientIntensity = 0.2;
    scene.lights.push_back(orc::Light{{-0.5, -0.8, 0.6}, {1.0, 1.0, 1.0}, 0.8});
    scene.camera = eye;

    const CapturedFrame lit = DrawModel(model, frame, lighting);
    const CapturedFrame unlit = DrawModel(model, frame);
    for (const CubeFace& face : kCubeFaces) {
        if (orc::Dot(face.normal, eye - face.center) <= 0.0) {
            continue;
        }
        orc::Surface surface;
        surface.albedo = orc::Albedo({1.0, 1.0, 1.0}, {face.kd[0], face.kd[1], face.kd[2]});
        int axis = 0;
        if (std::abs(face.normal.y) > 0.5) {
            axis = 1;
        } else if (std::abs(face.normal.z) > 0.5) {
            axis = 2;
        }
        const orc::Vec3 a = Axis((axis + 1) % 3);
        const orc::Vec3 b = Axis((axis + 2) % 3);
        for (const auto& [s, t] : std::array<std::array<double, 2>, 3>{{{0.0, 0.0}, {0.25, -0.2}, {-0.3, 0.3}}}) {
            const orc::Vec3 point = face.center + a * s + b * t;
            const PixelPos at = ProjectToPixel(frame, point);
            RequirePixel(lit, at.x, at.y, ToRgba(orc::Shade(scene, surface, point, face.normal)), 2,
                std::string(face.name) + " face lit by the oracle's equation");
        }
        const PixelPos centre = ProjectToPixel(frame, face.center);
        Require(!Matches(PixelAt(lit, centre.x, centre.y), PixelAt(unlit, centre.x, centre.y), 10),
            std::string(face.name) + ": lighting changes the face compared with the unlit frame");
    }
}

HOLLOW_TEST(Cube_OneSharedModelDrawnWithSeveralWorldMatrices) {
    using namespace DirectX;
    ScratchRoot root;
    const ModelHandle model = LoadCube(root);

    std::array<XMFLOAT4X4, 3> worlds{};
    XMStoreFloat4x4(&worlds[0], XMMatrixTranslation(-2.4f, 0.0f, 0.0f));
    XMStoreFloat4x4(&worlds[1], XMMatrixScaling(1.6f, 0.6f, 1.0f) * XMMatrixTranslation(0.3f, -1.2f, 0.0f));
    XMStoreFloat4x4(&worlds[2], XMMatrixRotationY(0.6f) * XMMatrixTranslation(2.4f, 0.4f, 0.5f));

    std::vector<RenderItem> items;
    for (const XMFLOAT4X4& world : worlds) {
        model->AppendRenderItems(world, items);
    }
    const std::size_t parts = model->Parts().size();
    RequireEqual(items.size(), parts * worlds.size(), "one render item per part and instance");
    for (std::size_t instance = 0; instance < worlds.size(); ++instance) {
        for (std::size_t part = 0; part < parts; ++part) {
            const RenderItem& item = items[instance * parts + part];
            Require(item.mesh == model->Parts()[part].mesh && item.material == model->Parts()[part].material,
                "every instance shares the model's GPU mesh and material");
            Require(std::equal(&item.world.m[0][0], &item.world.m[0][0] + 16, &worlds[instance].m[0][0]),
                "each instance keeps its own world matrix");
        }
    }

    const FrameMatrices frame = PerspectiveFrame({0.0f, 0.5f, -9.0f}, {0.0f, 0.0f, 0.0f});
    const CapturedFrame captured = Gpu().Capture(items, frame);

    // Each instance shows its OBJ +Z face (blue, the engine's -Z face) where the CPU places it.
    const CubeFace& blue = kCubeFaces[4];
    for (std::size_t instance = 0; instance < worlds.size(); ++instance) {
        const PixelPos at = ProjectToPixel(frame, TransformPoint(worlds[instance], blue.center));
        RequirePixel(captured, at.x, at.y, FlatColor(blue.kd), 2, "front face of instance " + std::to_string(instance));
    }
    // Instance 0 is seen from its right, instance 1 (flattened) from above.
    const PixelPos side = ProjectToPixel(frame, TransformPoint(worlds[0], kCubeFaces[0].center));
    RequirePixel(captured, side.x, side.y, FlatColor(kCubeFaces[0].kd), 2, "right face of instance 0");
    const PixelPos top = ProjectToPixel(frame, TransformPoint(worlds[1], kCubeFaces[2].center));
    RequirePixel(captured, top.x, top.y, FlatColor(kCubeFaces[2].kd), 2, "top face of the flattened instance 1");

    const PixelPos gap = ProjectToPixel(frame, {-1.2, 0.0, 0.0});
    RequireClearAt(captured, gap.x, gap.y, "between the instances");

    std::size_t stray = 0;
    for (std::size_t i = 0; i < PixelCount(captured); ++i) {
        const Rgba pixel = PixelByIndex(captured, i);
        bool known = IsClear(pixel);
        for (const CubeFace& face : kCubeFaces) {
            known = known || Matches(pixel, FlatColor(face.kd), 2);
        }
        stray += known ? 0u : 1u;
    }
    RequireEqual(stray, std::size_t{0}, "only the clear color and the six face colors appear");
}

HOLLOW_TEST(Material_SpecularOptionReachesTheMaterialsAndTheHighlight) {
    ScratchRoot root;
    root.Add("Models/materials.mtl", kQuadMaterials);
    root.Add("Models/grey.obj", QuadObj("grey", false));

    const ModelHandle matte = RequireValue(root.Manager().LoadModel("Models/grey.obj", kExactTexels));
    const ModelHandle glossy = RequireValue(root.Manager().LoadModel("Models/grey.obj",
        ModelOptions{SpecularParams{0.8f, 16.0f}, kPointClamp}));
    Require(matte != glossy, "the same file with other options is another model");
    RequireEqual(matte->Parts()[0].material->Specular().intensity, 0.0f, "matte by default");
    RequireEqual(glossy->Parts()[0].material->Specular().intensity, 0.8f, "specular intensity of the options");
    RequireEqual(glossy->Parts()[0].material->Specular().shininess, 16.0f, "shininess of the options");

    // A light that mirrors the view vector at pixel (560, 360): the highlight peaks there.
    const orc::Vec3 travel = MirrorLightTravel(WorldAtPixel(560, 360, 0.5));
    FrameLighting lighting;
    lighting.ambientIntensity = 0.1f;
    lighting.directionalLights[0] = DirectionalLight{
        {static_cast<float>(travel.x), static_cast<float>(travel.y), static_cast<float>(travel.z)},
        {1.0f, 1.0f, 1.0f}, 0.5f};
    lighting.directionalLightCount = 1;
    orc::Scene scene;
    scene.ambientIntensity = 0.1;
    scene.lights.push_back(orc::Light{travel, {1.0, 1.0, 1.0}, 0.5});

    orc::Surface matteSurface;
    matteSurface.albedo = orc::Albedo({1.0, 1.0, 1.0}, {0.5, 0.5, 0.5});
    orc::Surface glossySurface = matteSurface;
    glossySurface.specularIntensity = 0.8;
    glossySurface.shininess = 16.0;

    const CapturedFrame matteFrame = DrawModel(matte, {}, lighting);
    const CapturedFrame glossyFrame = DrawModel(glossy, {}, lighting);
    for (const auto& [x, y] : std::array<std::array<UINT, 2>, 4>{{{560, 360}, {300, 250}, {215, 160}, {590, 440}}}) {
        const orc::Vec3 point = WorldAtPixel(x, y, 0.5);
        RequirePixel(matteFrame, x, y, ToRgba(orc::Shade(scene, matteSurface, point, {0, 0, -1})), 3,
            "matte model, pixel " + std::to_string(x) + "," + std::to_string(y));
        RequirePixel(glossyFrame, x, y, ToRgba(orc::Shade(scene, glossySurface, point, {0, 0, -1})), 3,
            "glossy model, pixel " + std::to_string(x) + "," + std::to_string(y));
    }
    const Rgba peakMatte = PixelAt(matteFrame, 560, 360);
    const Rgba peakGlossy = PixelAt(glossyFrame, 560, 360);
    Require(peakGlossy[0] > peakMatte[0] + 40, "the highlight is clearly visible at its peak (" + Describe(peakMatte)
        + " versus " + Describe(peakGlossy) + ")");
}

// ---------------------------------------------------------------------------------------------
// Large meshes
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(Grid_ModelWithMoreThan65535VerticesDrawsWithoutHoles) {
    constexpr int kCells = 300;
    ScratchRoot root;
    root.Add("Models/grid.mtl", "newmtl grid\nKd 0.2 0.4 0.6\n");
    root.Add("Models/grid.obj", GridObj(kCells));

    const ModelHandle model = RequireValue(root.Manager().LoadModel("Models/grid.obj"));
    RequireEqual(model->Parts().size(), std::size_t{1}, "one part");
    const ModelPart& part = model->Parts()[0];
    RequireEqual(part.mesh->VertexCount(), static_cast<std::uint32_t>((kCells + 1) * (kCells + 1)),
        "the 301 x 301 corners are shared by the cells around them (90601 > 65535)");
    RequireEqual(part.mesh->IndexCount(), static_cast<std::uint32_t>(kCells * kCells * 6), "two triangles per cell");
    Require(part.mesh->VertexCount() > 65535u, "the test needs indices that do not fit in 16 bits");

    // The whole square is covered by shared-vertex triangles: no hole, no spill, one color. Indices
    // above 65535 that were cut to 16 bits would tear the picture apart.
    RequireOnlyRectangle(DrawModel(model), FootprintOf(Quad{}), {51, 102, 153, 255}, 1, "the grid");
}

// ---------------------------------------------------------------------------------------------
// Sharing and release of models, meshes, materials and textures
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(Cache_OneModelPerPathAndOptions) {
    ScratchRoot root;
    root.AddCopyOf("Textures/uvtest.png", TestAssetsDirectory() / "Textures/hollow_uvtest.png");
    root.Add("Models/materials.mtl", kQuadMaterials);
    root.Add("Models/quad.obj", QuadObj("uvtest"));
    root.Add("Models/other.obj", QuadObj("flat", false));

    const ModelHandle a = RequireValue(root.Manager().LoadModel("Models/quad.obj"));
    const ModelHandle b = RequireValue(root.Manager().LoadModel("models\\QUAD.obj"));
    const ModelHandle c = RequireValue(root.Manager().LoadModel("./Models/../Models/./quad.obj"));
    Require(a == b && b == c, "every spelling of the path is one cached model");
    RequireEqual(root.Manager().LiveModelCount(), std::size_t{1}, "one live model");
    RequireEqual(CountOccurrences(root.Log(), "Model loaded:"), std::size_t{1}, "read, parsed and uploaded once");
    RequireEqual(CountOccurrences(root.Log(), "Texture loaded:"), std::size_t{1}, "its texture was decoded once");
    Require(a->Source() == "Models/quad.obj", "the model remembers the normalized path it was loaded from");

    // Other options are another model with its own GPU mesh and material, but the same texture.
    const ModelHandle glossy = RequireValue(root.Manager().LoadModel("Models/quad.obj",
        ModelOptions{SpecularParams{0.5f, 8.0f}, {}}));
    const ModelHandle again = RequireValue(root.Manager().LoadModel("Models/quad.obj",
        ModelOptions{SpecularParams{0.5f, 8.0f}, {}}));
    const ModelHandle pointSampled = RequireValue(root.Manager().LoadModel("Models/quad.obj", kExactTexels));
    Require(glossy == again, "identical options give the cached model");
    Require(glossy != a && pointSampled != a && pointSampled != glossy, "different options give different models");
    Require(glossy->Parts()[0].mesh != a->Parts()[0].mesh, "each model has its own GPU mesh");
    Require(glossy->Parts()[0].material != a->Parts()[0].material, "and its own material");
    Require(glossy->Parts()[0].material->AlbedoTexture() == a->Parts()[0].material->AlbedoTexture()
            && pointSampled->Parts()[0].material->AlbedoTexture() == a->Parts()[0].material->AlbedoTexture(),
        "but all of them share one GPU texture");
    RequireEqual(root.Manager().LiveModelCount(), std::size_t{3}, "three models");
    RequireEqual(root.Manager().LiveTextureCount(), std::size_t{1}, "one texture");
    RequireEqual(CountOccurrences(root.Log(), "Texture loaded:"), std::size_t{1}, "still decoded once");

    const ModelHandle other = RequireValue(root.Manager().LoadModel("Models/other.obj"));
    Require(other != a, "another file is another model");
    RequireEqual(root.Manager().LiveModelCount(), std::size_t{4}, "four models");
}

HOLLOW_TEST(Cache_ModelsMeshesAndTexturesAreReleasedWithTheirLastUser) {
    ScratchRoot root;
    root.AddCopyOf("Textures/uvtest.png", TestAssetsDirectory() / "Textures/hollow_uvtest.png");
    root.Add("Models/materials.mtl", kQuadMaterials);
    root.Add("Models/quad.obj", QuadObj("uvtest"));

    std::weak_ptr<const Model> watchedModel;
    std::weak_ptr<const Mesh> watchedMesh;
    std::weak_ptr<const Material> watchedMaterial;
    std::weak_ptr<const Texture> watchedTexture;
    std::vector<RenderItem> items;
    {
        ModelHandle model = RequireValue(root.Manager().LoadModel("Models/quad.obj", kExactTexels));
        watchedModel = model;
        watchedMesh = model->Parts()[0].mesh;
        watchedMaterial = model->Parts()[0].material;
        watchedTexture = model->Parts()[0].material->AlbedoTexture();
        model->AppendRenderItems(kIdentity, items);
        RequireEqual(root.Manager().LiveModelCount(), std::size_t{1}, "alive while held");
    }

    // Render items own what they draw: the model object is gone, the picture still works.
    Require(watchedModel.expired(), "the model object is destroyed with its last handle");
    Require(!watchedMesh.expired() && !watchedMaterial.expired() && !watchedTexture.expired(),
        "the render items keep the mesh, the material and the texture alive");
    RequireEqual(root.Manager().LiveModelCount(), std::size_t{0}, "no live model");
    RequireEqual(root.Manager().LiveTextureCount(), std::size_t{1}, "the material keeps the texture");
    RequirePixel(Gpu().Capture(items), 300, 225, {255, 0, 0, 255}, 1, "drawing after the model is gone");

    items.clear();
    Require(watchedMesh.expired() && watchedMaterial.expired() && watchedTexture.expired(),
        "everything is released with the last render item");
    RequireEqual(root.Manager().LiveTextureCount(), std::size_t{0}, "no live texture");
    RequireEqual(root.Manager().PruneReleasedAssets(), std::size_t{2}, "the stale model and texture entries are pruned");
    RequireEqual(root.Manager().PruneReleasedAssets(), std::size_t{0}, "nothing left to prune");

    const ModelHandle reloaded = RequireValue(root.Manager().LoadModel("Models/quad.obj", kExactTexels));
    Require(reloaded && !reloaded->Parts().empty(), "an asset can be loaded again after its release");
    RequireEqual(CountOccurrences(root.Log(), "Model loaded:"), std::size_t{2}, "reloaded from disk");
}

// ---------------------------------------------------------------------------------------------
// Broken assets: reported once, never fatal, always something visible
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(Failure_MissingFileIsReportedOnceAndReplacedByTheFallbackModel) {
    ScratchRoot root;
    for (int attempt = 0; attempt < 3; ++attempt) {
        RequireError(root.Manager().LoadModel("Models/nope.obj"), ErrorCode::NotFound, "nope.obj");
    }
    RequireEqual(CountOccurrences(root.Log(), "Asset load failed"), std::size_t{1},
        "a repeated failure is written to the log once, not every frame");
    Require(Contains(root.Log(), "nope.obj"), "the log names the file");

    const ModelHandle fallback = root.Manager().LoadModelOrFallback("Models/nope.obj");
    Require(fallback == root.Manager().FallbackModel(), "LoadModelOrFallback returns the engine's stand-in");
    Require(fallback == root.Manager().LoadModelOrFallback("Models/also_missing.obj"), "the stand-in is one shared model");
    RequireEqual(fallback->Source(), std::string("(fallback model)"), "the stand-in says what it is");
    RequireEqual(root.Manager().LiveModelCount(), std::size_t{0}, "failures are not cached as models");

    const FrameMatrices frame = PerspectiveFrame({0.0f, 0.5f, -3.0f}, {0.0f, 0.5f, 0.0f});
    Require(CountNotClear(DrawModel(fallback, frame)) > 20000, "the stand-in is clearly visible");
}

HOLLOW_TEST(Failure_MalformedFilesFailWithoutLeavingGpuStateBehind) {
    ScratchRoot root;
    root.AddCopyOf("Textures/uvtest.png", TestAssetsDirectory() / "Textures/hollow_uvtest.png");
    root.Add("Models/materials.mtl", kQuadMaterials);
    root.AddBytes("Models/binary.obj", kTinyGif);
    root.Add("Models/empty.obj", "");
    root.Add("Models/no_faces.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\n");
    // The material library and its texture are fine; the geometry is not. Nothing may be uploaded.
    root.Add("Models/bad_index.obj", "mtllib materials.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nusemtl uvtest\nf 1/1 2/1 99/1\n");
    root.Add("Models/not_a_number.obj", "mtllib materials.mtl\nv 0 0 zero\nv 1 0 0\nv 0 1 0\nusemtl uvtest\nf 1 2 3\n");
    root.Add("Models/folder.obj/readme.txt", "a directory that looks like a model");

    RequireModelRejected(root.Manager().LoadModel("Models/binary.obj"), "binary.obj", "binary data");
    RequireModelRejected(root.Manager().LoadModel("Models/empty.obj"), "empty.obj", "empty file");
    RequireModelRejected(root.Manager().LoadModel("Models/no_faces.obj"), "no_faces.obj", "no triangle");
    const auto badIndex = root.Manager().LoadModel("Models/bad_index.obj");
    RequireModelRejected(badIndex, "bad_index.obj", "out-of-range index");
    Require(Contains(badIndex.GetError().message, "line 7"), "the error names the line: " + badIndex.GetError().Describe());
    const auto notANumber = root.Manager().LoadModel("Models/not_a_number.obj");
    RequireModelRejected(notANumber, "not_a_number.obj", "malformed number");
    Require(Contains(notANumber.GetError().message, "line 2"), "the error names the line: " + notANumber.GetError().Describe());
    Require(!root.Manager().LoadModel("Models/folder.obj").HasValue(), "a directory is not a model");

    RequireEqual(root.Manager().LiveModelCount(), std::size_t{0}, "no model was created");
    RequireEqual(root.Manager().LiveTextureCount(), std::size_t{0}, "the texture of a rejected model was never loaded");
    Require(!Contains(root.Log(), "Texture loaded"), "no GPU upload happened for any of the broken files");
    RequireEqual(CountOccurrences(root.Log(), "Asset load failed"), std::size_t{6}, "each distinct failure is logged once");
    for (int attempt = 0; attempt < 2; ++attempt) {
        (void)root.Manager().LoadModel("Models/bad_index.obj");
        (void)root.Manager().LoadModel("Models/binary.obj");
    }
    RequireEqual(CountOccurrences(root.Log(), "Asset load failed"), std::size_t{6}, "retrying every frame adds nothing");

    // Every failure still yields something drawable.
    for (const char* name : {"binary", "empty", "no_faces", "bad_index", "not_a_number"}) {
        Require(root.Manager().LoadModelOrFallback(std::string("Models/") + name + ".obj") == root.Manager().FallbackModel(),
            std::string(name) + " falls back");
    }

    // The failure is not sticky: the file is repaired and loads, and the broken attempt left nothing behind.
    root.Add("Models/bad_index.obj", "mtllib materials.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nusemtl uvtest\nf 1/1 2/1 3/1\n");
    {
        const ModelHandle repaired = RequireValue(root.Manager().LoadModel("Models/bad_index.obj"));
        RequireEqual(repaired->Parts()[0].mesh->VertexCount(), 3u, "the repaired model has its triangle");
        RequireEqual(root.Manager().LiveModelCount(), std::size_t{1}, "only the repaired model is alive");
    }

    // A successful load clears the memory of the earlier failure: once the model is released and
    // the file breaks again, that is a new event and it is reported again (once).
    RequireEqual(root.Manager().LiveModelCount(), std::size_t{0}, "the repaired model was released");
    root.Add("Models/bad_index.obj", "mtllib materials.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nusemtl uvtest\nf 1/1 2/1 99/1\n");
    RequireModelRejected(root.Manager().LoadModel("Models/bad_index.obj"), "bad_index.obj", "out-of-range index");
    RequireEqual(CountOccurrences(root.Log(), "Asset load failed"), std::size_t{7}, "a failure after a success is reported again");
    (void)root.Manager().LoadModel("Models/bad_index.obj");
    RequireEqual(CountOccurrences(root.Log(), "Asset load failed"), std::size_t{7}, "and still only once");
}

HOLLOW_TEST(Failure_MissingTextureOrLibraryStillGivesAVisibleModel) {
    ScratchRoot root;
    root.Add("Models/materials.mtl", kQuadMaterials);
    root.Add("Models/broken_texture.mtl", "newmtl broken\nKd 1 1 1\nmap_Kd ../Textures/not_there.png\n");
    root.Add("Models/broken_texture.obj", QuadObj("broken", true, "broken_texture.mtl"));
    root.Add("Models/no_library.obj", QuadObj("whatever", false, "missing.mtl"));
    root.Add("Models/undefined.obj", QuadObj("not_defined_anywhere", false));
    root.Add("Models/glossy.mtl", "newmtl shiny\nKd 0.2 0.4 0.6\nKs 1 1 1\nNs 50\nd 0.5\nillum 2\nmap_Bump bump.png\n");
    root.Add("Models/glossy.obj", QuadObj("shiny", false, "glossy.mtl"));

    // A texture that cannot be loaded is replaced by the visible checker; the model still loads.
    const ModelHandle broken = RequireValue(root.Manager().LoadModel("Models/broken_texture.obj", kExactTexels));
    Require(broken->Parts()[0].material->AlbedoTexture() == Gpu().Renderer().FallbackTexture(),
        "the material uses the engine's fallback texture");
    const CapturedFrame checker = DrawModel(broken);
    RequirePixel(checker, 300, 225, {255, 0, 255, 255}, 0, "top-left checker cell is magenta");
    RequirePixel(checker, 500, 225, {0, 0, 0, 255}, 0, "top-right checker cell is black");
    RequirePixel(checker, 300, 375, {0, 0, 0, 255}, 0, "bottom-left checker cell is black");
    RequirePixel(checker, 500, 375, {255, 0, 255, 255}, 0, "bottom-right checker cell is magenta");
    Require(Contains(root.Log(), "[ERROR] Asset load failed") && Contains(root.Log(), "not_there.png"),
        "the missing texture is reported as an error naming the file");
    Require(Contains(root.Log(), "[WARN] Model 'Models/broken_texture.obj': the texture 'Textures/not_there.png'")
            && Contains(root.Log(), "the fallback texture is shown"),
        "and the model says what that means for it");

    // A missing library or an undefined material gives the default material (Kd 0.8 grey) and a warning.
    const ModelHandle noLibrary = RequireValue(root.Manager().LoadModel("Models/no_library.obj"));
    RequireOnlyRectangle(DrawModel(noLibrary), FootprintOf(Quad{}), {204, 204, 204, 255}, 1, "default material, library missing");
    Require(Contains(root.Log(), "[WARN] Model 'Models/no_library.obj': Material library 'Models/missing.mtl' could not be read"),
        "the missing library is a warning, not an error");
    const ModelHandle undefined = RequireValue(root.Manager().LoadModel("Models/undefined.obj"));
    RequireOnlyRectangle(DrawModel(undefined), FootprintOf(Quad{}), {204, 204, 204, 255}, 1, "default material, material undefined");
    Require(Contains(root.Log(), "Material 'not_defined_anywhere'") && Contains(root.Log(), "the default material is used"),
        "the undefined material is named");

    // Properties the engine does not implement are ignored loudly, and the supported ones still apply.
    const ModelHandle glossy = RequireValue(root.Manager().LoadModel("Models/glossy.obj"));
    RequireOnlyRectangle(DrawModel(glossy), FootprintOf(Quad{}), {51, 102, 153, 255}, 1, "Kd applies, Ks/Ns/d/illum/map_Bump do not");
    RequireEqual(glossy->Parts()[0].material->Specular().intensity, 0.0f, "Ks is not imported: the model is matte");
    Require(Contains(root.Log(), "Unsupported material property 'Ks' was ignored")
            && Contains(root.Log(), "Unsupported material property 'map_Bump' was ignored"),
        "ignored properties are listed in the log");
    RequireEqual(CountOccurrences(root.Log(), "Asset load failed"), std::size_t{1}, "only the texture is an error");
}

HOLLOW_TEST(Failure_InvalidPathsOptionsAndMissingAssetRootAreRejectedCleanly) {
    ScratchRoot root;
    root.AddCopyOf("Textures/uvtest.png", TestAssetsDirectory() / "Textures/hollow_uvtest.png");
    root.Add("Models/materials.mtl", kQuadMaterials);
    root.Add("Models/quad.obj", QuadObj("uvtest"));
    root.Add("Models/quad.dae", QuadObj("uvtest"));

    const char* invalid[] = {"", "   ", "../quad.obj", "Models/../../x.obj", "/etc/passwd.obj", "C:/Windows/x.obj",
        "\\\\server\\share\\x.obj", "Models/bad|name.obj", "Models/what?.obj", "Models/trailing.", ".", ".."};
    for (const char* path : invalid) {
        auto result = root.Manager().LoadModel(path);
        Require(!result.HasValue(), std::string("'") + path + "' must be rejected");
        Require(result.GetError().code == ErrorCode::InvalidArgument,
            std::string("'") + path + "' is an invalid argument, not a missing file: " + result.GetError().Describe());
        Require(root.Manager().LoadModelOrFallback(path) == root.Manager().FallbackModel(), std::string("'") + path + "' falls back");
    }

    RequireError(root.Manager().LoadModel("Models/quad.dae"), ErrorCode::Unsupported, "only Wavefront OBJ");

    // Invalid options are refused before anything is read or uploaded, even for an existing file.
    const ModelOptions badOptions[] = {
        {SpecularParams{-1.0f, 32.0f}, {}},
        {SpecularParams{0.5f, 0.0f}, {}},
        {SpecularParams{0.5f, 5000.0f}, {}},
        {SpecularParams{kNaN, 32.0f}, {}},
        {SpecularParams{0.5f, kNaN}, {}},
        {SpecularParams{}, TextureSampling{static_cast<TextureFilter>(9), TextureAddress::Wrap}},
        {SpecularParams{}, TextureSampling{TextureFilter::Point, static_cast<TextureAddress>(5)}},
    };
    for (const ModelOptions& options : badOptions) {
        RequireError(root.Manager().LoadModel("Models/quad.obj", options), ErrorCode::InvalidArgument, "Invalid model options");
    }
    RequireEqual(root.Manager().LiveModelCount(), std::size_t{0}, "no model was created for invalid options");
    RequireEqual(root.Manager().LiveTextureCount(), std::size_t{0}, "no texture was loaded for invalid options");

    // Without an asset root every load fails with a clear message and falls back; nothing is searched elsewhere.
    std::ostringstream log;
    Logger logger(log);
    AssetManager noRoot(logger, Gpu().Renderer(), std::nullopt);
    RequireError(noRoot.LoadModel("Models/quad.obj"), ErrorCode::NotFound, "no asset root");
    Require(noRoot.LoadModelOrFallback("Models/quad.obj") == noRoot.FallbackModel(), "the model falls back as well");
    RequireError(noRoot.LoadModel("../outside.obj"), ErrorCode::InvalidArgument, "outside.obj");
}

// ---------------------------------------------------------------------------------------------
// The engine's stand-in model
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(Fallback_ModelIsTheDocumentedCheckerBox) {
    ScratchRoot root;
    const ModelHandle& fallback = root.Manager().FallbackModel();
    Require(&fallback == &root.Manager().FallbackModel(), "created once, then shared");
    RequireEqual(fallback->Parts().size(), std::size_t{1}, "one part");
    const ModelPart& part = fallback->Parts()[0];
    RequireEqual(part.mesh->VertexCount(), 24u, "a box with hard edges");
    RequireEqual(part.mesh->IndexCount(), 36u, "twelve triangles");
    Require(part.material->AlbedoTexture() == Gpu().Renderer().FallbackTexture(), "textured with the engine's checker");
    RequireNear(fallback->Bounds().min.x, -0.5, 1e-6, "box min x");
    RequireNear(fallback->Bounds().min.y, 0.0, 1e-6, "the base lies on y = 0");
    RequireNear(fallback->Bounds().min.z, -0.5, 1e-6, "box min z");
    RequireNear(fallback->Bounds().max.x, 0.5, 1e-6, "box max x");
    RequireNear(fallback->Bounds().max.y, 1.0, 1e-6, "one unit tall");
    RequireNear(fallback->Bounds().max.z, 0.5, 1e-6, "box max z");

    // Seen from the front, the face shows the 2 x 2 checker upright: magenta top-left, black top-right.
    const FrameMatrices frame = PerspectiveFrame({0.0f, 0.5f, -3.0f}, {0.0f, 0.5f, 0.0f});
    const CapturedFrame captured = DrawModel(fallback, frame);
    RequirePixel(captured, 348, 248, {255, 0, 255, 255}, 3, "top-left cell is magenta");
    RequirePixel(captured, 452, 248, {0, 0, 0, 255}, 3, "top-right cell is black");
    RequirePixel(captured, 348, 352, {0, 0, 0, 255}, 3, "bottom-left cell is black");
    RequirePixel(captured, 452, 352, {255, 0, 255, 255}, 3, "bottom-right cell is magenta");
    std::size_t magenta = 0;
    std::size_t black = 0;
    for (std::size_t i = 0; i < PixelCount(captured); ++i) {
        const Rgba pixel = PixelByIndex(captured, i);
        if (IsClear(pixel)) {
            continue;
        }
        Require(pixel[1] <= 2 && std::abs(pixel[0] - pixel[2]) <= 2,
            "the stand-in only shows magenta, black and their blends, got " + Describe(pixel));
        magenta += pixel[0] > 200 ? 1u : 0u;
        black += pixel[0] < 20 ? 1u : 0u;
    }
    Require(magenta > 4000 && black > 4000, "both checker colors are well represented");
}

// ---------------------------------------------------------------------------------------------
// The shipped model
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(Obelisk_ShippedModelHasTheDocumentedStructure) {
    Harness assets;
    const ModelHandle model = RequireValue(assets.Manager().LoadModel("Models/hollow_obelisk.obj"));
    RequireEqual(model->Source(), std::string("Models/hollow_obelisk.obj"), "source path");

    struct Expected {
        const char* name;
        std::uint32_t vertices;
        std::uint32_t indices;
        float minY;
        float maxY;
        float half;
    };
    const std::array<Expected, 4> parts{{
        {"plinth", 24, 36, 0.0f, 0.3f, 1.1f},
        {"step", 24, 36, 0.3f, 0.6f, 0.8f},
        {"shaft", 24, 36, 0.6f, 3.3f, 0.55f},
        {"cap", 16, 18, 3.3f, 3.9f, 0.38f},
    }};
    RequireEqual(model->Parts().size(), parts.size(), "plinth, step, shaft and cap");
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const ModelPart& part = model->Parts()[i];
        RequireEqual(part.name, std::string(parts[i].name), "part name");
        RequireEqual(part.mesh->VertexCount(), parts[i].vertices, std::string(parts[i].name) + " vertices");
        RequireEqual(part.mesh->IndexCount(), parts[i].indices, std::string(parts[i].name) + " indices");
        RequireNear(part.bounds.min.y, parts[i].minY, 1e-5, std::string(parts[i].name) + " bottom");
        RequireNear(part.bounds.max.y, parts[i].maxY, 1e-5, std::string(parts[i].name) + " top");
        RequireNear(part.bounds.max.x, parts[i].half, 1e-5, std::string(parts[i].name) + " half width");
        RequireNear(part.bounds.min.z, -parts[i].half, 1e-5, std::string(parts[i].name) + " half depth");
    }
    RequireNear(model->Bounds().min.x, -1.1, 1e-5, "model min x");
    RequireNear(model->Bounds().min.y, 0.0, 1e-5, "the base lies on y = 0");
    RequireNear(model->Bounds().max.y, 3.9, 1e-5, "3.9 m tall");
    RequireNear(model->Bounds().max.z, 1.1, 1e-5, "model max z");

    const Material& stone = *model->Parts()[0].material;
    Require(model->Parts()[1].material == model->Parts()[0].material && model->Parts()[2].material == model->Parts()[0].material,
        "plinth, step and shaft share one material");
    Require(model->Parts()[3].material != model->Parts()[0].material, "the cap has its own warm material");
    const Material& capstone = *model->Parts()[3].material;
    RequireNear(stone.BaseColor().x, 1.0, 1e-6, "stone Kd red");
    RequireNear(stone.BaseColor().y, 1.0, 1e-6, "stone Kd green");
    RequireNear(stone.BaseColor().z, 1.0, 1e-6, "stone Kd blue");
    RequireNear(capstone.BaseColor().x, 1.0, 1e-6, "cap Kd red");
    RequireNear(capstone.BaseColor().y, 0.86, 1e-6, "cap Kd green");
    RequireNear(capstone.BaseColor().z, 0.5, 1e-6, "cap Kd blue");
    Require(stone.HasTexture() && capstone.AlbedoTexture() == stone.AlbedoTexture(), "both materials share the stone texture");
    RequireEqual(stone.AlbedoTexture()->Width(), 128u, "texture width");
    RequireEqual(stone.AlbedoTexture()->Height(), 128u, "texture height");
    RequireEqual(stone.AlbedoTexture()->MipLevels(), 8u, "mip chain down to 1 x 1");
    RequireEqual(stone.Specular().intensity, 0.0f, "matte unless the caller asks for a highlight");

    const std::string log = assets.Log();
    Require(Contains(log, "Model loaded: Models/hollow_obelisk.obj (4 parts, 88 vertices, 42 triangles, 2 materials)."),
        "the load is summarized in the log: " + log);
    Require(Contains(log, "Texture loaded: Textures/hollow_stone.png (128 x 128, 8 mips)."), "the texture was loaded once");
    Require(!Contains(log, "[WARN]") && !Contains(log, "[ERROR]"), "the shipped model loads without a single warning: " + log);
}

HOLLOW_TEST(Obelisk_RendersWithItsSilhouetteTextureAndTint) {
    Harness assets;
    const ModelHandle model = RequireValue(assets.Manager().LoadModel("Models/hollow_obelisk.obj"));
    const FrameMatrices frame = PerspectiveFrame({0.0f, 2.0f, -8.0f}, {0.0f, 2.0f, 0.0f});
    const CapturedFrame captured = DrawModel(model, frame);

    // Silhouette: the apex, the front-bottom edge of the plinth and its left and right sides, all
    // projected on the CPU from the documented dimensions.
    const ScreenPoint apex = ProjectToScreen(frame, {0.0, 3.9, 0.0});
    const auto apexX = static_cast<UINT>(apex.x);
    RequireCoveredAt(captured, apexX, static_cast<UINT>(apex.y + 8.0), "just below the tip");
    RequireClearAt(captured, apexX, static_cast<UINT>(apex.y - 5.0), "just above the tip");
    const ScreenPoint foot = ProjectToScreen(frame, {0.0, 0.0, -1.1});
    RequireCoveredAt(captured, 400, static_cast<UINT>(foot.y - 6.0), "just above the front edge of the plinth");
    RequireClearAt(captured, 400, static_cast<UINT>(foot.y + 6.0), "just below the plinth, nothing else is drawn");
    const ScreenPoint right = ProjectToScreen(frame, {1.1, 0.15, -1.1});
    const ScreenPoint left = ProjectToScreen(frame, {-1.1, 0.15, -1.1});
    const auto row = static_cast<UINT>(right.y);
    RequireCoveredAt(captured, static_cast<UINT>(right.x - 6.0), row, "inside the right side of the plinth");
    RequireClearAt(captured, static_cast<UINT>(right.x + 6.0), row, "outside the right side of the plinth");
    RequireCoveredAt(captured, static_cast<UINT>(left.x + 6.0), row, "inside the left side of the plinth");
    RequireClearAt(captured, static_cast<UINT>(left.x - 6.0), row, "outside the left side of the plinth");

    // Texture and tint: the stone is textured (it has detail and the warm grey of the image), the
    // cap is the same stone tinted warm by its own Kd.
    const PixelPos shaftAt = ProjectToPixel(frame, {0.0, 2.0, -0.4619});
    const WindowStats shaft = MeasureWindow(captured, shaftAt.x, shaftAt.y, 20);
    RequireEqual(shaft.clearPixels, std::size_t{0}, "the shaft window is fully covered");
    RequireEqual(shaft.magentaPixels, std::size_t{0}, "the real texture is shown, not the magenta fallback");
    for (std::size_t c = 0; c < 3; ++c) {
        Require(shaft.mean[c] > 90.0 && shaft.mean[c] < 200.0, "stone brightness is plausible, channel "
            + std::to_string(c) + " has the mean " + std::to_string(shaft.mean[c]));
    }
    Require(shaft.mean[0] > shaft.mean[2] + 5.0 && shaft.mean[0] < shaft.mean[2] + 60.0, "the stone is a warm grey");
    Require(shaft.redDeviation > 3.0, "the stone shows texture detail (deviation " + std::to_string(shaft.redDeviation) + ")");

    const PixelPos capAt = ProjectToPixel(frame, {0.0, 3.6, -0.19});
    const WindowStats cap = MeasureWindow(captured, capAt.x, capAt.y, 3);
    RequireEqual(cap.clearPixels, std::size_t{0}, "the cap window is fully covered");
    RequireEqual(cap.magentaPixels, std::size_t{0}, "the cap uses the real texture too");
    const double shaftWarmth = shaft.mean[0] - shaft.mean[2];
    const double capWarmth = cap.mean[0] - cap.mean[2];
    Require(capWarmth > shaftWarmth + 30.0, "the cap's Kd 1.0 0.86 0.5 tints it clearly warmer than the shaft (cap "
        + std::to_string(capWarmth) + ", shaft " + std::to_string(shaftWarmth) + ")");
}

HOLLOW_TEST(Obelisk_ImportedNormalsMatchTheLightingOracle) {
    Harness assets;
    const ModelHandle model = RequireValue(assets.Manager().LoadModel("Models/hollow_obelisk.obj"));
    const orc::Vec3 eye{0.0, 2.0, -8.0};
    const FrameMatrices frame = PerspectiveFrame({0.0f, 2.0f, -8.0f}, {0.0f, 2.0f, 0.0f});

    FrameLighting lighting;
    lighting.ambientColor = {1.0f, 1.0f, 1.0f};
    lighting.ambientIntensity = 0.2f;
    lighting.directionalLights[0] = DirectionalLight{{0.0f, -1.0f, 0.3f}, {1.0f, 1.0f, 1.0f}, 0.6f};
    lighting.directionalLightCount = 1;
    orc::Scene scene;
    scene.ambientIntensity = 0.2;
    scene.lights.push_back(orc::Light{{0.0, -1.0, 0.3}, {1.0, 1.0, 1.0}, 0.6});
    scene.camera = eye;

    // The albedo cancels when the same pixel is compared lit and unlit: the ratio, in linear
    // light, is (ambient + diffuse) of the face. The oracle predicts it from the face normal that
    // the OBJ file declares, converted to the engine's space (z negated).
    const CapturedFrame unlit = DrawModel(model, frame);
    const CapturedFrame lit = DrawModel(model, frame, lighting);
    struct Probe {
        const char* name;
        orc::Vec3 point;
        orc::Vec3 normal;
        UINT half;
        std::size_t minimumSamples;
    };
    const std::array<Probe, 2> probes{{
        {"shaft front face", {0.0, 2.0, -0.4619}, {0.0, 0.062839, -0.998024}, 20, 1000},
        {"cap front face", {0.0, 3.6, -0.19}, {0.0, 0.535052, -0.844819}, 3, 30},
    }};
    double previousFactor = -1.0;
    for (const Probe& probe : probes) {
        const orc::Surface white;
        const double factor = orc::DecodeSrgb(orc::Shade(scene, white, probe.point, probe.normal).x);
        Require(std::abs(factor - previousFactor) > 0.1, "the two faces are lit differently");
        previousFactor = factor;
        const PixelPos at = ProjectToPixel(frame, probe.point);
        std::size_t checked = 0;
        for (UINT y = at.y - probe.half; y <= at.y + probe.half; ++y) {
            for (UINT x = at.x - probe.half; x <= at.x + probe.half; ++x) {
                const Rgba u = PixelAt(unlit, x, y);
                const Rgba l = PixelAt(lit, x, y);
                for (std::size_t c = 0; c < 3; ++c) {
                    const double unlitLinear = orc::DecodeSrgb(static_cast<double>(u[c]) / 255.0);
                    if (unlitLinear < 0.08) {
                        continue; // too dark for a meaningful ratio (8-bit quantization)
                    }
                    const double ratio = orc::DecodeSrgb(static_cast<double>(l[c]) / 255.0) / unlitLinear;
                    if (std::abs(ratio - factor) > 0.05) {
                        throw TestFailure(std::string(probe.name) + ": pixel (" + std::to_string(x) + "," + std::to_string(y)
                            + ") channel " + std::to_string(c) + " is lit by the factor " + std::to_string(ratio)
                            + ", the oracle predicts " + std::to_string(factor));
                    }
                    ++checked;
                }
            }
        }
        Require(checked >= probe.minimumSamples, std::string(probe.name) + ": enough pixels were comparable ("
            + std::to_string(checked) + ")");
    }
}

// ---------------------------------------------------------------------------------------------
// Renderer API
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(Renderer_CreateMeshValidatesMeshDataBeforeTouchingTheGpu) {
    D3D11Renderer& renderer = Gpu().Renderer();
    const MeshData box = RequireValue(MakeBoxMeshData({-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f}));
    const MeshHandle mesh = renderer.CreateMesh(box);
    Require(mesh->IsIndexed(), "uploaded as an indexed mesh");
    RequireEqual(mesh->VertexCount(), 24u, "vertices");
    RequireEqual(mesh->IndexCount(), 36u, "indices");

    MeshData bad = box;
    bad.indices[5] = 24;
    RequireRejectedMesh(renderer, bad, "index 5", "index equal to the vertex count");
    bad = box;
    bad.indices.back() = 0xFFFFFFFFu;
    RequireRejectedMesh(renderer, bad, "index 35", "index far out of range");
    bad = box;
    bad.indices.pop_back();
    RequireRejectedMesh(renderer, bad, "multiple of three", "partial triangle");
    bad = box;
    bad.vertices[3].position[1] = kNaN;
    RequireRejectedMesh(renderer, bad, "vertex 3", "non-finite position");
    bad = box;
    bad.vertices[7].uv[0] = std::numeric_limits<float>::infinity();
    RequireRejectedMesh(renderer, bad, "vertex 7", "non-finite texture coordinate");
    bad = box;
    bad.vertices[9].color[2] = kNaN;
    RequireRejectedMesh(renderer, bad, "vertex 9", "non-finite color");
    RequireRejectedMesh(renderer, MeshData{}, "no vertices", "empty mesh");
    bad = box;
    bad.indices.clear();
    RequireRejectedMesh(renderer, bad, "no indices", "mesh without triangles");

    // A zero or non-finite normal is legal: such a triangle is shaded with its geometric normal.
    bad = box;
    bad.vertices[0].normal = {0.0f, 0.0f, 0.0f};
    bad.vertices[1].normal = {kNaN, kNaN, kNaN};
    const MeshHandle flatShaded = renderer.CreateMesh(bad);
    Require(flatShaded != nullptr, "meshes with unusable normals are accepted");

    // The rejected uploads left the renderer in working order.
    const FrameMatrices frame = PerspectiveFrame({0.0f, 0.0f, -3.0f}, {0.0f, 0.0f, 0.0f});
    const MaterialHandle material = renderer.CreateMaterial({0.2f, 0.4f, 0.6f, 1.0f});
    const std::array<RenderItem, 1> items{{Item(mesh, material)}};
    RequirePixel(Gpu().Capture(items, frame), 400, 300, {51, 102, 153, 255}, 1, "the valid mesh draws after the failures");
}

HOLLOW_TEST(Model_CreateRejectsPartsThatCannotBeDrawn) {
    D3D11Renderer& renderer = Gpu().Renderer();
    const MeshData box = RequireValue(MakeBoxMeshData({-0.5f, 0.0f, -0.5f}, {0.5f, 1.0f, 0.5f}));
    const MeshHandle mesh = renderer.CreateMesh(box);
    const MaterialHandle material = renderer.CreateMaterial();
    const MeshBounds bounds = ComputeBounds(box.vertices);

    RequireError(Model::Create("empty", {}), ErrorCode::InvalidArgument, "at least one part");
    std::vector<ModelPart> noMesh;
    noMesh.push_back(ModelPart{"a", {}, material, bounds});
    RequireError(Model::Create("noMesh", std::move(noMesh)), ErrorCode::InvalidArgument, "has no mesh");
    std::vector<ModelPart> noMaterial;
    noMaterial.push_back(ModelPart{"a", mesh, {}, bounds});
    RequireError(Model::Create("noMaterial", std::move(noMaterial)), ErrorCode::InvalidArgument, "has no material");
    std::vector<ModelPart> badBounds;
    badBounds.push_back(ModelPart{"a", mesh, material, MeshBounds{{kNaN, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}}});
    RequireError(Model::Create("badBounds", std::move(badBounds)), ErrorCode::InvalidArgument, "non-finite bounds");

    std::vector<ModelPart> valid;
    valid.push_back(ModelPart{"left", mesh, material, MeshBounds{{-2.0f, 0.0f, -1.0f}, {-1.0f, 1.0f, 1.0f}}});
    valid.push_back(ModelPart{"right", mesh, material, MeshBounds{{1.0f, 0.0f, -1.0f}, {3.0f, 2.0f, 1.0f}}});
    const ModelHandle model = RequireValue(Model::Create("(test model)", std::move(valid)));
    RequireEqual(model->Source(), std::string("(test model)"), "source");
    RequireEqual(model->Parts().size(), std::size_t{2}, "parts");
    RequireNear(model->Bounds().min.x, -2.0, 0.0, "union min x");
    RequireNear(model->Bounds().max.x, 3.0, 0.0, "union max x");
    RequireNear(model->Bounds().max.y, 2.0, 0.0, "union max y");

    // AppendRenderItems appends: existing items stay, one item per part follows, and it keeps working
    // for several calls with different matrices.
    std::vector<RenderItem> items;
    items.push_back(Item(mesh));
    DirectX::XMFLOAT4X4 moved = kIdentity;
    moved._41 = 5.0f;
    model->AppendRenderItems(moved, items);
    model->AppendRenderItems(kIdentity, items);
    RequireEqual(items.size(), std::size_t{5}, "one existing item and two calls with two parts each");
    RequireEqual(items[1].world._41, 5.0f, "first call keeps its matrix");
    RequireEqual(items[3].world._41, 0.0f, "second call keeps its matrix");
}

int main(int argc, char* argv[]) {
    return RunGpuSuite("HollowModelRenderTests", argc, argv);
}
