// GPU tests of the scene's render list (0.11). The scene is asked for its render items, the items
// are drawn through the production path and the pixels read back from the real render target; the
// result is compared with a list built by hand (explicit matrices, no scene) and with the pixel
// footprint computed on the CPU. The quads use solid colors and no texture, so no texel-border
// ambiguity can enter the comparison (see the 0.10 note about GPUs choosing either texel on an
// exact border); a quad edge falling within rounding distance of a pixel boundary cannot change
// which pixel centers it covers.

#include "Engine/Assets/MeshData.h"
#include "Engine/Renderer/Model.h"
#include "Engine/World/Scene.h"
#include "Engine/World/Transform.h"

#include "GpuTestSupport.h"

#include <SDL3/SDL_main.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

using namespace hollow;
using namespace hollow::test;
using DirectX::XMFLOAT3;
using DirectX::XMMATRIX;

namespace {

// Colors whose sRGB encoding is exact at the channel extremes, so the expected 8-bit pixel is known
// without a color-space round trip.
constexpr std::array<float, 4> kRed{1.0f, 0.0f, 0.0f, 1.0f};
constexpr std::array<float, 4> kGreen{0.0f, 1.0f, 0.0f, 1.0f};
constexpr std::array<float, 4> kBlue{0.0f, 0.0f, 1.0f, 1.0f};
constexpr std::array<float, 4> kYellow{1.0f, 1.0f, 0.0f, 1.0f};
constexpr Rgba kRedPixel{255, 0, 0, 255};
constexpr Rgba kGreenPixel{0, 255, 0, 255};
constexpr Rgba kBluePixel{0, 0, 255, 255};
constexpr Rgba kYellowPixel{255, 255, 0, 255};

MaterialHandle SolidMaterial(const std::array<float, 4>& color) {
    return Gpu().Renderer().CreateMaterial({color[0], color[1], color[2], color[3]});
}

// The unit quad [-0.5, 0.5]^2 at depth 0.5: an entity's transform alone decides where it appears.
// With identity view and projection world space is normalized device coordinates.
MeshHandle UnitQuad() {
    Quad quad;
    quad.depth = 0.5f;
    return MakeQuadMesh(Gpu().Renderer(), quad);
}

DirectX::XMFLOAT4X4 Store(const XMMATRIX& matrix) {
    DirectX::XMFLOAT4X4 result;
    DirectX::XMStoreFloat4x4(&result, matrix);
    return result;
}

RenderItem HandBuilt(const MeshHandle& mesh, const MaterialHandle& material, const XMMATRIX& world) {
    RenderItem item;
    item.mesh = mesh;
    item.material = material;
    item.world = Store(world);
    return item;
}

EntityId Spawn(Scene& scene, const MeshHandle& mesh, const MaterialHandle& material, XMFLOAT3 position,
        float scale, EntityId parent = {}) {
    EntityDesc description;
    description.transform.position = position;
    description.transform.scale = {scale, scale, scale};
    description.mesh = mesh;
    description.material = material;
    description.parent = parent;
    return RequireValue(scene.Create(description));
}

// Pixels covered by the unit quad scaled by `scale` and centred at (x, y) in normalized device
// coordinates.
PixelRect RectOf(float x, float y, float scale) {
    Quad quad;
    quad.left = x - 0.5f * scale;
    quad.right = x + 0.5f * scale;
    quad.top = y + 0.5f * scale;
    quad.bottom = y - 0.5f * scale;
    return FootprintOf(quad);
}

void RequireFilled(const CapturedFrame& frame, const PixelRect& rect, const Rgba& expected, const std::string& label) {
    Require(rect.Width() > 0 && rect.Height() > 0, label + ": the footprint is not empty");
    for (UINT y = rect.y0; y < rect.y1; ++y) {
        for (UINT x = rect.x0; x < rect.x1; ++x) {
            RequirePixel(frame, x, y, expected, 0, label);
        }
    }
}

void RequireClear(const CapturedFrame& frame, const PixelRect& rect, const std::string& label) {
    RequireFilled(frame, rect, kClearPixel, label + " (nothing drawn)");
}

std::size_t CountDifferingPixels(const CapturedFrame& a, const CapturedFrame& b) {
    Require(a.width == b.width && a.height == b.height, "captures have the same size");
    std::size_t differing = 0;
    for (std::size_t offset = 0; offset < a.rgba.size(); offset += 4) {
        if (!std::equal(a.rgba.begin() + static_cast<std::ptrdiff_t>(offset),
                a.rgba.begin() + static_cast<std::ptrdiff_t>(offset) + 4,
                b.rgba.begin() + static_cast<std::ptrdiff_t>(offset))) {
            ++differing;
        }
    }
    return differing;
}

std::size_t CountDrawnPixels(const CapturedFrame& frame) {
    std::size_t drawn = 0;
    for (std::size_t offset = 0; offset < frame.rgba.size(); offset += 4) {
        const Rgba pixel{frame.rgba[offset], frame.rgba[offset + 1], frame.rgba[offset + 2], frame.rgba[offset + 3]};
        if (!Matches(pixel, kClearPixel, 0)) {
            ++drawn;
        }
    }
    return drawn;
}

// The scene used by several cases:
//
//     A (red)     B (green)         two roots sharing one mesh, different materials
//     C (blue)  D (yellow)          children of the mesh-less node P, which is scaled by 0.5
//
// P sits at (0, -0.5) with scale 0.5; C and D are unit quads at local (+0.5, 0) and (-0.5, 0), which
// puts them side by side below A and B, each 0.5 wide in world space.
struct Layout {
    Scene scene;
    MeshHandle quad;
    MaterialHandle red, green, blue, yellow;
    EntityId a, b, p, c, d;

    Layout() {
        quad = UnitQuad();
        red = SolidMaterial(kRed);
        green = SolidMaterial(kGreen);
        blue = SolidMaterial(kBlue);
        yellow = SolidMaterial(kYellow);
        a = Spawn(scene, quad, red, {-0.5f, 0.5f, 0.0f}, 0.5f);
        b = Spawn(scene, quad, green, {0.5f, 0.5f, 0.0f}, 0.5f);
        EntityDesc node;
        node.transform.position = {0.0f, -0.5f, 0.0f};
        node.transform.scale = {0.5f, 0.5f, 0.5f};
        p = RequireValue(scene.Create(node));
        c = Spawn(scene, quad, blue, {0.5f, 0.0f, 0.0f}, 1.0f, p);
        d = Spawn(scene, quad, yellow, {-0.5f, 0.0f, 0.0f}, 1.0f, p);
    }

    // The same four items written out with explicit matrices (scale, then translation; a child's
    // local matrix times its parent's world matrix) and no scene involved.
    std::vector<RenderItem> HandBuiltItems() const {
        const XMMATRIX parentWorld = DirectX::XMMatrixScaling(0.5f, 0.5f, 0.5f)
            * DirectX::XMMatrixTranslation(0.0f, -0.5f, 0.0f);
        return {
            HandBuilt(quad, red, DirectX::XMMatrixScaling(0.5f, 0.5f, 0.5f) * DirectX::XMMatrixTranslation(-0.5f, 0.5f, 0.0f)),
            HandBuilt(quad, green, DirectX::XMMatrixScaling(0.5f, 0.5f, 0.5f) * DirectX::XMMatrixTranslation(0.5f, 0.5f, 0.0f)),
            HandBuilt(quad, blue, DirectX::XMMatrixTranslation(0.5f, 0.0f, 0.0f) * parentWorld),
            HandBuilt(quad, yellow, DirectX::XMMatrixTranslation(-0.5f, 0.0f, 0.0f) * parentWorld),
        };
    }

    PixelRect RectA() const { return RectOf(-0.5f, 0.5f, 0.5f); }
    PixelRect RectB() const { return RectOf(0.5f, 0.5f, 0.5f); }
    PixelRect RectC() const { return RectOf(0.25f, -0.5f, 0.5f); }
    PixelRect RectD() const { return RectOf(-0.25f, -0.5f, 0.5f); }
};

HOLLOW_TEST(SceneRenderListDrawsTheExpectedFootprints) {
    Layout layout;
    const CapturedFrame frame = Gpu().Capture(layout.scene.BuildRenderItems());
    RequireFilled(frame, layout.RectA(), kRedPixel, "A");
    RequireFilled(frame, layout.RectB(), kGreenPixel, "B");
    RequireFilled(frame, layout.RectC(), kBluePixel, "C (child of a scaled node)");
    RequireFilled(frame, layout.RectD(), kYellowPixel, "D (child of a scaled node)");
    // Geometry sanity check of the expectation itself: A is 200 x 150 pixels, C and D are 200 x 150.
    RequireEqual(layout.RectA().Width(), 200u, "A width");
    RequireEqual(layout.RectC().Height(), 150u, "C height");
    RequireEqual(layout.RectC().x0, 400u, "C starts at the screen centre");
    RequireEqual(layout.RectD().x1, 400u, "D ends at the screen centre");
    // Nothing else is drawn: the covered area is exactly the four rectangles.
    RequireEqual(CountDrawnPixels(frame), std::size_t{4} * 200 * 150, "no stray pixels");
    RequireClear(frame, RectOf(0.0f, 0.0f, 0.2f), "the empty centre");
}

HOLLOW_TEST(SceneRenderListMatchesAHandBuiltList) {
    Layout layout;
    const CapturedFrame fromScene = Gpu().Capture(layout.scene.BuildRenderItems());
    const std::vector<RenderItem> handBuilt = layout.HandBuiltItems();
    const CapturedFrame fromHand = Gpu().Capture(handBuilt);
    RequireEqual(CountDifferingPixels(fromScene, fromHand), std::size_t{0},
        "the scene's list and the hand-built list render identically");
    Require(CountDrawnPixels(fromScene) > 0, "and they do render something");
}

HOLLOW_TEST(InactiveDestroyedAndMovedEntitiesFollowTheScene) {
    Layout layout;
    Scene& scene = layout.scene;
    CapturedFrame frame = Gpu().Capture(scene.BuildRenderItems());
    RequireFilled(frame, layout.RectA(), kRedPixel, "A before");

    RequireOk(scene.SetActive(layout.a, false));
    frame = Gpu().Capture(scene.BuildRenderItems());
    RequireClear(frame, layout.RectA(), "A deactivated");
    RequireFilled(frame, layout.RectB(), kGreenPixel, "B unaffected");

    // Deactivating the mesh-less node hides both children, whose own flags are still on.
    RequireOk(scene.SetActive(layout.p, false));
    frame = Gpu().Capture(scene.BuildRenderItems());
    RequireClear(frame, layout.RectC(), "C hidden with its parent");
    RequireClear(frame, layout.RectD(), "D hidden with its parent");
    RequireFilled(frame, layout.RectB(), kGreenPixel, "B still drawn");

    RequireOk(scene.SetActive(layout.p, true));
    RequireOk(scene.SetActive(layout.a, true));
    frame = Gpu().Capture(scene.BuildRenderItems());
    RequireFilled(frame, layout.RectA(), kRedPixel, "A back");
    RequireFilled(frame, layout.RectC(), kBluePixel, "C back");
    RequireFilled(frame, layout.RectD(), kYellowPixel, "D back");

    // Removal: the entity disappears and its stale id cannot bring it back or touch anything else.
    RequireOk(scene.Destroy(layout.b));
    frame = Gpu().Capture(scene.BuildRenderItems());
    RequireClear(frame, layout.RectB(), "B destroyed");
    RequireError(scene.SetActive(layout.b, true), ErrorCode::NotFound, "stale");
    RequireError(scene.SetPosition(layout.b, {0.0f, 0.0f, 0.0f}), ErrorCode::NotFound, "stale");
    frame = Gpu().Capture(scene.BuildRenderItems());
    RequireClear(frame, layout.RectB(), "B still gone after stale-id calls");

    // Moving: A shifts by +0.25 in x, which is exactly 100 pixels.
    RequireOk(scene.SetPosition(layout.a, {-0.25f, 0.5f, 0.0f}));
    frame = Gpu().Capture(scene.BuildRenderItems());
    const PixelRect moved = RectOf(-0.25f, 0.5f, 0.5f);
    RequireEqual(moved.x0, layout.RectA().x0 + 100, "the expected shift is 100 pixels");
    RequireFilled(frame, moved, kRedPixel, "A at its new position");
    RequireClear(frame, PixelRect{layout.RectA().x0, layout.RectA().y0, moved.x0, layout.RectA().y1}, "A's old strip");

    // Moving the node by +0.5 in x (200 pixels) moves both of its children.
    RequireOk(scene.SetPosition(layout.p, {0.5f, -0.5f, 0.0f}));
    frame = Gpu().Capture(scene.BuildRenderItems());
    RequireFilled(frame, RectOf(0.75f, -0.5f, 0.5f), kBluePixel, "C follows its parent");
    RequireFilled(frame, RectOf(0.25f, -0.5f, 0.5f), kYellowPixel, "D follows its parent");
    RequireClear(frame, PixelRect{200, layout.RectD().y0, 400, layout.RectD().y1}, "D's old position");
}

HOLLOW_TEST(ManyEntitiesShareOneMeshAndFourMaterials) {
    Scene scene;
    const MeshHandle quad = UnitQuad();
    const std::array<MaterialHandle, 4> materials{
        SolidMaterial(kRed), SolidMaterial(kGreen), SolidMaterial(kBlue), SolidMaterial(kYellow)};
    const std::array<Rgba, 4> pixels{kRedPixel, kGreenPixel, kBluePixel, kYellowPixel};
    std::vector<RenderItem> handBuilt;
    constexpr int kColumns = 20;
    constexpr int kRows = 20;
    constexpr float kScale = 0.05f;
    for (int row = 0; row < kRows; ++row) {
        for (int column = 0; column < kColumns; ++column) {
            const float x = -0.95f + 0.1f * static_cast<float>(column);
            const float y = 0.95f - 0.1f * static_cast<float>(row);
            const std::size_t material = static_cast<std::size_t>(column + row) % 4;
            Spawn(scene, quad, materials[material], {x, y, 0.0f}, kScale);
            handBuilt.push_back(HandBuilt(quad, materials[material],
                DirectX::XMMatrixScaling(kScale, kScale, kScale) * DirectX::XMMatrixTranslation(x, y, 0.0f)));
        }
    }
    RequireEqual(scene.Count(), std::size_t{400}, "four hundred entities");
    const CapturedFrame fromScene = Gpu().Capture(scene.BuildRenderItems());
    const CapturedFrame fromHand = Gpu().Capture(handBuilt);
    RequireEqual(CountDifferingPixels(fromScene, fromHand), std::size_t{0}, "identical to the hand-built list");
    // Spot checks: the four corners and the centre-ish cells show their own material's color.
    for (const auto& [column, row] : std::array<std::pair<int, int>, 5>{{{0, 0}, {19, 0}, {0, 19}, {19, 19}, {10, 7}}}) {
        const float x = -0.95f + 0.1f * static_cast<float>(column);
        const float y = 0.95f - 0.1f * static_cast<float>(row);
        const PixelRect rect = RectOf(x, y, kScale);
        const PixelRect inner{rect.x0 + 2, rect.y0 + 2, rect.x1 - 2, rect.y1 - 2};
        RequireFilled(fromScene, inner, pixels[static_cast<std::size_t>(column + row) % 4],
            "cell " + std::to_string(column) + "," + std::to_string(row));
    }
}

HOLLOW_TEST(ModelEntitiesDrawLikeTheModelItself) {
    D3D11Renderer& renderer = Gpu().Renderer();
    // A two-part model: a wide low box and a narrow tall one with a different material.
    const MeshData base = RequireValue(MakeBoxMeshData({-1.0f, 0.0f, -1.0f}, {1.0f, 0.5f, 1.0f}));
    const MeshData spire = RequireValue(MakeBoxMeshData({-0.25f, 0.5f, -0.25f}, {0.25f, 2.0f, 0.25f}));
    std::vector<ModelPart> parts;
    parts.push_back(ModelPart{"base", renderer.CreateMesh(base),
        renderer.CreateMaterial({0.8f, 0.6f, 0.4f, 1.0f}, {}, {}, SpecularParams{0.3f, 24.0f}), ComputeBounds(base.vertices)});
    parts.push_back(ModelPart{"spire", renderer.CreateMesh(spire),
        renderer.CreateMaterial({0.4f, 0.6f, 0.9f, 1.0f}, {}, {}, SpecularParams{0.0f, 8.0f}), ComputeBounds(spire.vertices)});
    const ModelHandle model = RequireValue(Model::Create("(two boxes)", std::move(parts)));

    FrameMatrices frameMatrices;
    frameMatrices.view = Store(DirectX::XMMatrixIdentity());
    frameMatrices.projection = Store(DirectX::XMMatrixPerspectiveFovLH(
        DirectX::XM_PI / 3.0f, static_cast<float>(kTargetWidth) / static_cast<float>(kTargetHeight), 0.1f, 100.0f));
    FrameLighting lighting;
    lighting.ambientColor = {0.6f, 0.7f, 0.9f};
    lighting.ambientIntensity = 0.3f;
    lighting.directionalLights[0] = DirectionalLight{{0.4f, -0.7f, 0.5f}, {1.0f, 0.95f, 0.85f}, 1.0f};
    lighting.directionalLightCount = 1;

    Scene scene;
    Transform placement;
    placement.position = {0.5f, -1.0f, 6.0f};
    placement.scale = {2.0f, 2.0f, 2.0f};
    const EntityId root = RequireValue(scene.CreateModel(*model, placement));
    RequireEqual(scene.Count(), std::size_t{3}, "root and two parts");

    std::vector<RenderItem> handBuilt;
    model->AppendRenderItems(Store(DirectX::XMMatrixScaling(2.0f, 2.0f, 2.0f) * DirectX::XMMatrixTranslation(0.5f, -1.0f, 6.0f)), handBuilt);

    const CapturedFrame fromScene = Gpu().Capture(scene.BuildRenderItems(), frameMatrices, lighting);
    const CapturedFrame fromModel = Gpu().Capture(handBuilt, frameMatrices, lighting);
    Require(CountDrawnPixels(fromScene) > 5000, "the model is clearly visible");
    RequireEqual(CountDifferingPixels(fromScene, fromModel), std::size_t{0},
        "a model placed through the scene renders exactly like the model's own render items");

    // Moving the root moves the whole model: the picture changes, and moving it back restores it.
    RequireOk(scene.SetPosition(root, {-1.5f, -1.0f, 6.0f}));
    const CapturedFrame moved = Gpu().Capture(scene.BuildRenderItems(), frameMatrices, lighting);
    Require(CountDifferingPixels(fromScene, moved) > 5000, "moving the root moves every part");
    Require(CountDrawnPixels(moved) > 5000, "and it is still visible");
    RequireOk(scene.SetPosition(root, {0.5f, -1.0f, 6.0f}));
    const CapturedFrame restored = Gpu().Capture(scene.BuildRenderItems(), frameMatrices, lighting);
    RequireEqual(CountDifferingPixels(fromScene, restored), std::size_t{0}, "and moving it back restores the picture");

    RequireOk(scene.SetActive(root, false));
    const CapturedFrame hidden = Gpu().Capture(scene.BuildRenderItems(), frameMatrices, lighting);
    RequireEqual(CountDrawnPixels(hidden), std::size_t{0}, "a deactivated model draws nothing");
}

} // namespace

int main(int argc, char* argv[]) {
    return RunGpuSuite("HollowSceneRenderTests", argc, argv);
}
