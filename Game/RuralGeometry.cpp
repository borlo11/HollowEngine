#include "Game/RuralGeometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace hollow::game::rural {
namespace {

using Point = std::array<float, 3>;
using Color = std::array<float, 4>;
using Uv = std::array<float, 2>;

Point Sub(const Point& a, const Point& b) {
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

Point Normal(const Point& a, const Point& b, const Point& c) {
    const Point ab = Sub(b, a);
    const Point ac = Sub(c, a);
    const Point n{ab[1] * ac[2] - ab[2] * ac[1], ab[2] * ac[0] - ab[0] * ac[2],
        ab[0] * ac[1] - ab[1] * ac[0]};
    const float inverse = 1.0f / std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    return {n[0] * inverse, n[1] * inverse, n[2] * inverse};
}

// All coordinates come from the common object space, rather than restarting at each board.
Uv SurfaceUv(const Point& p, const Point& n) {
    const float ax = std::abs(n[0]);
    const float ay = std::abs(n[1]);
    const float az = std::abs(n[2]);
    if (ay >= ax && ay >= az) {
        return {p[0] * 4.0f, (n[1] > 0.0f ? -p[2] : p[2]) * 4.0f};
    }
    if (az >= ax) {
        return {(n[2] < 0.0f ? p[0] : -p[0]) * 4.0f, -p[1] * 4.0f};
    }
    return {(n[0] < 0.0f ? -p[2] : p[2]) * 4.0f, -p[1] * 4.0f};
}

void Quad(MeshData& mesh, const Point& a, const Point& b, const Point& c, const Point& d,
        const Color& tint) {
    const Point n = Normal(a, b, c);
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (const Point& p : {a, b, c, d}) {
        mesh.vertices.emplace_back(p, tint, SurfaceUv(p, n), n);
    }
    for (const std::uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) {
        mesh.indices.push_back(base + i);
    }
}

void Triangle(MeshData& mesh, const Point& a, const Point& b, const Point& c, const Color& tint) {
    const Point n = Normal(a, b, c);
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (const Point& p : {a, b, c}) {
        mesh.vertices.emplace_back(p, tint, SurfaceUv(p, n), n);
    }
    mesh.indices.insert(mesh.indices.end(), {base, base + 1u, base + 2u});
}

void Box(MeshData& mesh, const Point& low, const Point& high, const Color& tint) {
    const float x0 = low[0], y0 = low[1], z0 = low[2];
    const float x1 = high[0], y1 = high[1], z1 = high[2];
    Quad(mesh, {x0, y1, z0}, {x1, y1, z0}, {x1, y0, z0}, {x0, y0, z0}, tint);
    Quad(mesh, {x1, y1, z1}, {x0, y1, z1}, {x0, y0, z1}, {x1, y0, z1}, tint);
    Quad(mesh, {x0, y1, z1}, {x0, y1, z0}, {x0, y0, z0}, {x0, y0, z1}, tint);
    Quad(mesh, {x1, y1, z0}, {x1, y1, z1}, {x1, y0, z1}, {x1, y0, z0}, tint);
    Quad(mesh, {x0, y1, z0}, {x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}, tint);
    Quad(mesh, {x0, y0, z1}, {x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, tint);
}

Color TimberTint(int ordinal) {
    // No global random state: mesh regeneration is byte-for-byte repeatable.
    constexpr std::array<float, 7> variation{.94f, .99f, .90f, .96f, 1.0f, .92f, .97f};
    const float value = variation[static_cast<std::size_t>(ordinal) % variation.size()];
    return {value, value * .96f, value * .89f, 1.0f};
}

constexpr Color kTrim{.76f, .73f, .66f, 1.0f};

// All wall fragments share one siding grid from Y=0. Window/door openings clip
// the existing courses instead of restarting the board phase or its relief.
// Restarting at .72 above a window produced visible steps at both window edges
// (and tiny shadows resembling cracks across the middle of an unbroken board).
void WallStrip(MeshData& mesh, float a0, float a1, float y0, float y1, bool alongX, bool positiveSide,
        int tintOffset) {
    constexpr float course = .05f;
    const int first = static_cast<int>(std::floor(y0 / course + .0001f));
    const int end = static_cast<int>(std::ceil(y1 / course - .0001f));
    for (int ordinal = first; ordinal < end; ++ordinal) {
        const float y = std::max(y0, static_cast<float>(ordinal) * course);
        const float top = std::min(y1, static_cast<float>(ordinal + 1) * course);
        // Keep alternate clapboards measurably recessed. The larger 4 mm step
        // separates their depth samples at grazing angles without changing the
        // course grid, UV frame, winding, normals or triangle density.
        const float relief = (ordinal % 2 == 0) ? .0f : .004f;
        // Corner posts, window trim and upper beams reach the unit boundary.
        // Keep the boards 1/1000 unit behind that skin, so their outward faces
        // never share exactly the same depth with those separate pieces.
        constexpr float outerEdge = .499f;
        const float outer = positiveSide ? outerEdge - relief : -outerEdge + relief;
        const float inner = positiveSide ? .465f : -.465f;
        const float lo = positiveSide ? inner : outer;
        const float hi = positiveSide ? outer : inner;
        if (alongX) {
            Box(mesh, {a0, y, lo}, {a1, top, hi}, TimberTint(ordinal + tintOffset));
        } else {
            Box(mesh, {lo, y, a0}, {hi, top, a1}, TimberTint(ordinal + tintOffset));
        }
    }
}

void Post(MeshData& mesh, float x, float z, float halfWidth, float height, int ordinal) {
    Box(mesh, {x - halfWidth, 0.0f, z - halfWidth}, {x + halfWidth, height, z + halfWidth},
        TimberTint(ordinal));
}

} // namespace

MeshData MakeGabledRoof() {
    MeshData mesh;
    const Color roof{.94f, .96f, .97f, 1.0f};
    const Color gable{.79f, .81f, .80f, 1.0f};
    // Top slopes form a true silhouette; the ridge is not a flat box placed on a cabin.
    Quad(mesh, {-.5f, 0, .5f}, {0, .45f, .5f}, {0, .45f, -.5f}, {-.5f, 0, -.5f}, roof);
    Quad(mesh, {0, .45f, -.5f}, {0, .45f, .5f}, {.5f, 0, .5f}, {.5f, 0, -.5f}, roof);
    // Metal.png varies across U. Put U along the ridge so its constant-U channels
    // run from ridge to eave, as corrugated roof sheets do. Keep both slopes in
    // the same object-space texture frame, with no restart at their shared ridge.
    for (auto& vertex : mesh.vertices) {
        vertex.uv = {vertex.position[2] * 4.0f, vertex.position[0] * 4.0f};
    }
    Triangle(mesh, {-.5f, 0, -.5f}, {0, .45f, -.5f}, {.5f, 0, -.5f}, gable);
    Triangle(mesh, {.5f, 0, .5f}, {0, .45f, .5f}, {-.5f, 0, .5f}, gable);
    Quad(mesh, {-.5f, 0, .5f}, {-.5f, 0, -.5f}, {.5f, 0, -.5f}, {.5f, 0, .5f}, gable);
    return mesh;
}

MeshData MakeCabinShell() {
    MeshData mesh;
    // Front: a walk-through entrance to the left of a separate glazed opening.
    WallStrip(mesh, -.5f, -.30f, 0, 1, true, false, 0);
    WallStrip(mesh, -.30f, -.10f, .70f, 1, true, false, 0);
    WallStrip(mesh, -.10f, .12f, 0, 1, true, false, 0);
    WallStrip(mesh, .12f, .38f, 0, .42f, true, false, 0);
    WallStrip(mesh, .12f, .38f, .72f, 1, true, false, 0);
    WallStrip(mesh, .38f, .5f, 0, 1, true, false, 0);
    // Rear wall and two side walls; side windows keep the cabin visibly hollow from outside.
    WallStrip(mesh, -.5f, .5f, 0, 1, true, true, 2);
    for (const bool positive : {false, true}) {
        WallStrip(mesh, -.465f, -.10f, 0, 1, false, positive, 1);
        WallStrip(mesh, -.10f, .18f, 0, .42f, false, positive, 1);
        WallStrip(mesh, -.10f, .18f, .72f, 1, false, positive, 1);
        WallStrip(mesh, .18f, .465f, 0, 1, false, positive, 1);
    }
    // A floor provides an interior rather than a dark, bottomless facade.
    for (int board = 0; board < 14; ++board) {
        const float x = -.465f + static_cast<float>(board) * .93f / 14.0f;
        Box(mesh, {x, 0, -.465f}, {x + .93f / 14.0f - .001f, .012f, .465f}, TimberTint(board + 2));
    }
    // Structural posts and top beams remain within the unit footprint.
    for (const float x : {-.4825f, .4825f}) {
        for (const float z : {-.4825f, .4825f}) {
            Post(mesh, x, z, .0175f, 1.0f, 3);
        }
    }
    Box(mesh, {-.5f, .96f, -.5f}, {.5f, 1, -.46f}, kTrim);
    Box(mesh, {-.5f, .96f, .46f}, {.5f, 1, .5f}, kTrim);
    // Recessed door jambs and window frame preserve every opening.
    for (const float x : {-.309f, -.091f}) {
        Box(mesh, {x - .009f, 0, -.5f}, {x + .009f, .718f, -.455f}, kTrim);
    }
    Box(mesh, {-.318f, .70f, -.5f}, {-.082f, .724f, -.455f}, kTrim);
    for (const float x : {.111f, .389f}) {
        Box(mesh, {x - .009f, .40f, -.5f}, {x + .009f, .742f, -.455f}, kTrim);
    }
    for (const float y : {.411f, .731f}) {
        Box(mesh, {.102f, y - .009f, -.5f}, {.398f, y + .009f, -.455f}, kTrim);
    }
    // A small mullion makes the window readable at player height.
    Box(mesh, {.246f, .42f, -.485f}, {.254f, .72f, -.466f}, kTrim);
    for (const bool positive : {false, true}) {
        const float x0 = positive ? .455f : -.5f;
        const float x1 = positive ? .5f : -.455f;
        for (const float z : {-.109f, .189f}) {
            Box(mesh, {x0, .40f, z - .009f}, {x1, .742f, z + .009f}, kTrim);
        }
        for (const float y : {.411f, .731f}) {
            Box(mesh, {x0, y - .009f, -.118f}, {x1, y + .009f, .198f}, kTrim);
        }
    }
    return mesh;
}

MeshData MakeFenceSegment() {
    MeshData mesh;
    for (const float x : {-.465f, .465f}) {
        Box(mesh, {x - .035f, 0, -.065f}, {x + .035f, .91f, .065f}, kTrim);
        // Pitched post caps shed rain and break the flat-top silhouette.
        Triangle(mesh, {x - .035f, .91f, -.065f}, {x, 1, -.065f}, {x + .035f, .91f, -.065f}, kTrim);
        Triangle(mesh, {x + .035f, .91f, .065f}, {x, 1, .065f}, {x - .035f, .91f, .065f}, kTrim);
        Quad(mesh, {x - .035f, .91f, .065f}, {x, 1, .065f}, {x, 1, -.065f}, {x - .035f, .91f, -.065f}, kTrim);
        Quad(mesh, {x, 1, -.065f}, {x, 1, .065f}, {x + .035f, .91f, .065f}, {x + .035f, .91f, -.065f}, kTrim);
    }
    Box(mesh, {-.5f, .36f, -.03f}, {.5f, .44f, .03f}, TimberTint(0));
    Box(mesh, {-.5f, .72f, -.03f}, {.5f, .80f, .03f}, TimberTint(2));
    return mesh;
}

MeshData MakeBridgeDeck() {
    MeshData mesh;
    constexpr int count = 22;
    constexpr float step = 1.0f / static_cast<float>(count);
    for (int board = 0; board < count; ++board) {
        const float z = -.5f + static_cast<float>(board) * step;
        const float edge0 = board == 0 ? -.5f : z + .0015f;
        const float edge1 = board == count - 1 ? .5f : z + step - .0015f;
        // Small underside variation leaves a level, collision-friendly walking surface.
        const float depth = (board % 3 == 0) ? .048f : .044f;
        Box(mesh, {-.5f, -depth, edge0}, {.5f, 0, edge1}, TimberTint(board));
    }
    for (const float x : {-.32f, .32f}) {
        Box(mesh, {x - .045f, -.12f, -.5f}, {x + .045f, -.044f, .5f}, kTrim);
    }
    return mesh;
}

MeshData MakePorchFrame() {
    MeshData mesh;
    for (const float x : {-.475f, .475f}) {
        for (const float z : {-.475f, .475f}) {
            Post(mesh, x, z, .025f, 1.0f, 1);
        }
    }
    for (const float z : {-.475f, .475f}) {
        Box(mesh, {-.5f, .94f, z - .025f}, {.5f, 1, z + .025f}, kTrim);
    }
    for (const float x : {-.475f, .475f}) {
        Box(mesh, {x - .025f, .94f, -.45f}, {x + .025f, 1, .45f}, kTrim);
        for (const float y : {.24f, .45f}) {
            Box(mesh, {x - .018f, y, -.45f}, {x + .018f, y + .025f, .45f}, kTrim);
        }
        // Narrow vertical balusters are spaced widely enough to leave the porch open.
        for (int baluster = 0; baluster < 6; ++baluster) {
            const float z = -.375f + static_cast<float>(baluster) * .15f;
            Box(mesh, {x - .012f, .12f, z - .012f}, {x + .012f, .475f, z + .012f}, TimberTint(baluster));
        }
    }
    for (const float y : {.24f, .45f}) {
        Box(mesh, {-.45f, y, .457f}, {-.30f, y + .025f, .493f}, kTrim);
        Box(mesh, {-.10f, y, .457f}, {.45f, y + .025f, .493f}, kTrim);
        Box(mesh, {-.45f, y, -.493f}, {-.30f, y + .025f, -.457f}, kTrim);
        Box(mesh, {-.10f, y, -.493f}, {.45f, y + .025f, -.457f}, kTrim);
    }
    return mesh;
}

} // namespace hollow::game::rural
