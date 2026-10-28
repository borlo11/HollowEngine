#include "Game/RuralGeometry.h"
#include "TestSupport.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

using namespace hollow;
using namespace hollow::test;

namespace {

using Point = std::array<float, 3>;
using Factory = MeshData (*)();

Point Cross(const Point& a, const Point& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0]};
}

Point Sub(const Point& a, const Point& b) {
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

float Dot(const Point& a, const Point& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

void RequireBounds(const MeshData& mesh, const Point& min, const Point& max) {
    const auto bounds = ComputeBounds(mesh.vertices);
    RequireNear(bounds.min.x, min[0], 1e-6, "minimum X");
    RequireNear(bounds.min.y, min[1], 1e-6, "minimum Y");
    RequireNear(bounds.min.z, min[2], 1e-6, "minimum Z");
    RequireNear(bounds.max.x, max[0], 1e-6, "maximum X");
    RequireNear(bounds.max.y, max[1], 1e-6, "maximum Y");
    RequireNear(bounds.max.z, max[2], 1e-6, "maximum Z");
}

bool CoversEnd(const MeshData& mesh, float x, float y, bool front = true) {
    const float side = front ? -1.0f : 1.0f;
    const Point point{x, y, side * .5f};
    for (std::size_t index = 0; index < mesh.indices.size(); index += 3) {
        const auto& a = mesh.vertices[mesh.indices[index]].position;
        const auto& b = mesh.vertices[mesh.indices[index + 1]].position;
        const auto& c = mesh.vertices[mesh.indices[index + 2]].position;
        // Test every surface at this end, including recessed inner faces and trim.
        if (a[2] * side < .45f || b[2] * side < .45f || c[2] * side < .45f) {
            continue;
        }
        const Point normal = Cross(Sub(b, a), Sub(c, a));
        if (std::abs(normal[2]) < 1e-8f) {
            continue;
        }
        const float ab = Cross(Sub(b, a), Sub(point, a))[2];
        const float bc = Cross(Sub(c, b), Sub(point, b))[2];
        const float ca = Cross(Sub(a, c), Sub(point, c))[2];
        if ((ab >= -1e-8f && bc >= -1e-8f && ca >= -1e-8f)
                || (ab <= 1e-8f && bc <= 1e-8f && ca <= 1e-8f)) {
            return true;
        }
    }
    return false;
}

struct FacadeSample { float depth; std::array<float,4> tint; bool found; };
FacadeSample FrontAt(const MeshData& mesh,float x,float y) {
    FacadeSample sample{1,{0,0,0,0},false};
    const Point point{x,y,-.5f};
    for (std::size_t i=0;i<mesh.indices.size();i+=3) {
        const auto& a=mesh.vertices[mesh.indices[i]];
        const auto& b=mesh.vertices[mesh.indices[i+1]];
        const auto& c=mesh.vertices[mesh.indices[i+2]];
        if (a.normal[2]>-.999f || a.position[2]>-.49f) continue;
        const float ab=Cross(Sub(b.position,a.position),Sub(point,a.position))[2];
        const float bc=Cross(Sub(c.position,b.position),Sub(point,b.position))[2];
        const float ca=Cross(Sub(a.position,c.position),Sub(point,c.position))[2];
        const bool inside=(ab>=-1e-8f && bc>=-1e-8f && ca>=-1e-8f)
            || (ab<=1e-8f && bc<=1e-8f && ca<=1e-8f);
        if (inside && a.position[2]<sample.depth) {
            sample={a.position[2],a.color,true};
        }
    }
    return sample;
}

} // namespace

HOLLOW_TEST(RuralPieces_AreDeterministicValidMeshesWithOutwardUnitNormals) {
    const std::array<Factory, 5> factories{game::rural::MakeGabledRoof, game::rural::MakeCabinShell,
        game::rural::MakeFenceSegment, game::rural::MakeBridgeDeck, game::rural::MakePorchFrame};
    for (const Factory factory : factories) {
        const auto mesh = factory();
        const auto repeated = factory();
        RequireOk(ValidateMeshData(mesh));
        RequireEqual(mesh.indices, repeated.indices, "deterministic indices");
        RequireEqual(mesh.vertices.size(), repeated.vertices.size(), "deterministic vertex count");
        for (std::size_t index = 0; index < mesh.vertices.size(); ++index) {
            const auto& vertex = mesh.vertices[index];
            const auto& again = repeated.vertices[index];
            RequireEqual(vertex.position, again.position, "deterministic positions");
            RequireEqual(vertex.normal, again.normal, "deterministic normals");
            RequireEqual(vertex.uv, again.uv, "deterministic UVs");
            RequireEqual(vertex.color, again.color, "deterministic tint");
            RequireNear(Dot(vertex.normal, vertex.normal), 1, 1e-5, "unit normal");
            for (const float channel : vertex.color) {
                Require(channel > 0 && channel <= 1, "bounded nonzero vertex tint");
            }
        }
        for (std::size_t index = 0; index < mesh.indices.size(); index += 3) {
            const auto& a = mesh.vertices[mesh.indices[index]];
            const auto& b = mesh.vertices[mesh.indices[index + 1]];
            const auto& c = mesh.vertices[mesh.indices[index + 2]];
            const Point area = Cross(Sub(b.position, a.position), Sub(c.position, a.position));
            Require(Dot(area, area) > 1e-15f, "triangle has nonzero area");
            Require(Dot(area, a.normal) > 0, "triangle winding agrees with first normal");
            Require(Dot(area, b.normal) > 0, "triangle winding agrees with second normal");
            Require(Dot(area, c.normal) > 0, "triangle winding agrees with third normal");
        }
    }
}

HOLLOW_TEST(RuralRoof_HasTwoPitchedSlopesAndThePromisedRidge) {
    const auto roof = game::rural::MakeGabledRoof();
    RequireBounds(roof, {-.5f, 0, -.5f}, {.5f, .45f, .5f});
    std::size_t leftSlope = 0;
    std::size_t rightSlope = 0;
    for (const auto& vertex : roof.vertices) {
        if (vertex.normal[1] > .5f && vertex.normal[0] < -.5f) {
            ++leftSlope;
            RequireNear(vertex.position[1], (vertex.position[0] + .5f) * .9f, 1e-6, "left roof plane");
        }
        if (vertex.normal[1] > .5f && vertex.normal[0] > .5f) {
            ++rightSlope;
            RequireNear(vertex.position[1], (.5f - vertex.position[0]) * .9f, 1e-6, "right roof plane");
        }
    }
    Require(leftSlope >= 4 && rightSlope >= 4, "both roof halves have pitched geometry");
    bool ridgeRepeat = false;
    bool eaveRepeat = false;
    for (const auto& a : roof.vertices) {
        if (a.normal[1] <= .5f) continue;
        for (const auto& b : roof.vertices) {
            if (b.normal[1] <= .5f) continue;
            if (a.position[2] == b.position[2]) {
                RequireNear(a.uv[0], b.uv[0], 1e-6, "metal channels stay constant from ridge to eave");
                if (std::abs(a.position[0] - b.position[0]) > .49f) {
                    Require(std::abs(a.uv[1] - b.uv[1]) > 1.9f, "metal V advances along the roof slope");
                    eaveRepeat = true;
                }
            }
            if (a.position[0] == b.position[0]) {
                RequireNear(a.uv[1], b.uv[1], 1e-6, "metal V stays constant along the ridge");
                if (std::abs(a.position[2] - b.position[2]) > .99f) {
                    RequireNear(std::abs(a.uv[0] - b.uv[0]), 4, 1e-6, "four U repeats along the ridge");
                    ridgeRepeat = true;
                }
            }
        }
    }
    Require(ridgeRepeat && eaveRepeat, "slope UV orientation is checked on both texture axes");
}

HOLLOW_TEST(RuralCabin_HasWalkThroughDoorAndOpenWindowRatherThanPaintedFacade) {
    const auto cabin = game::rural::MakeCabinShell();
    RequireBounds(cabin, {-.5f, 0, -.5f}, {.5f, 1, .5f});
    Require(!CoversEnd(cabin, -.20f, .35f), "doorway has no facade triangles");
    Require(!CoversEnd(cabin, .18f, .57f), "window opening has no facade triangles");
    Require(CoversEnd(cabin, -.40f, .35f), "wall remains beside doorway");
    Require(CoversEnd(cabin, -.20f, .85f), "door header has siding above it");
    Require(CoversEnd(cabin, .18f, .25f), "siding continues beneath the window");
    // Matching UVs at shared siding-course boundaries prevent each board restarting a texture.
    bool sharedCourseEdge = false;
    for (const auto& a : cabin.vertices) {
        if (a.normal != Point{0, 0, -1}) {
            continue;
        }
        for (const auto& b : cabin.vertices) {
            if (&a != &b && a.position == b.position && a.normal == b.normal) {
                RequireEqual(a.uv, b.uv, "matching facade position has continuous texture coordinates");
                sharedCourseEdge = true;
            }
        }
    }
    Require(sharedCourseEdge, "at least two siding courses meet at shared vertices");
}

HOLLOW_TEST(RuralCabin_AlternatingClapboardsHaveAStableDepthSeparation) {
    const auto cabin = game::rural::MakeCabinShell();
    bool hasRecessedCourse = false;
    bool hasUnrecessedCourse = false;
    for (const auto& vertex : cabin.vertices) {
        if (vertex.normal != Point{0, 0, -1} || vertex.position[2] <= -.4995f
                || vertex.position[2] >= -.49f) {
            continue;
        }
        const bool unrecessed = std::abs(vertex.position[2] + .499f) < 1e-6f;
        const bool recessed = std::abs(vertex.position[2] + .495f) < 1e-6f;
        Require(unrecessed || recessed, "siding depth uses only the two board planes");
        hasUnrecessedCourse = hasUnrecessedCourse || unrecessed;
        hasRecessedCourse = hasRecessedCourse || recessed;
    }
    Require(hasUnrecessedCourse && hasRecessedCourse,
        "alternating clapboards have a measurable anti-z-fighting depth step");
    RequireNear(std::abs((-.499f) - (-.495f)), .004f, 1e-6,
        "alternating clapboard depth step is four millimetres");
}

HOLLOW_TEST(RuralCabin_SidingAboveOpeningsKeepsTheSameCourseDepthAndTintAsAdjacentWall) {
    const auto cabin=game::rural::MakeCabinShell();
    // Front window begins its upper wall fragment at .72 and the door at .70.
    // Neither fragment may shift a horizontal board or the board's tint: those
    // discontinuities become dark stepped edges under grazing sunlight.
    for (const float height:{.761f,.811f,.861f,.911f,.944f}) {
        const auto uninterrupted=FrontAt(cabin,.045f,height);
        Require(uninterrupted.found,"reference wall surface exists");
        Require(uninterrupted.depth>-.4995f,"siding stays behind the separate frame/beam plane, avoiding coplanar faces");
        for (const float x:{-.20f,.25f,.45f}) {
            const auto fragment=FrontAt(cabin,x,height);
            Require(fragment.found,"wall surface exists above the retained opening");
            RequireNear(fragment.depth,uninterrupted.depth,1e-7,"same course has no spurious depth step at the window/door band");
            RequireEqual(fragment.tint,uninterrupted.tint,"same board does not restart its tint at an opening");
        }
    }
    Require(!CoversEnd(cabin,-.20f,.35f),"alignment repair leaves the original doorway empty");
    Require(!CoversEnd(cabin,.18f,.57f),"alignment repair leaves the original window empty");
}

HOLLOW_TEST(RuralBridge_IsLevelButHasActualPlankGapsAndSupportBeams) {
    const auto bridge = game::rural::MakeBridgeDeck();
    RequireBounds(bridge, {-.5f, -.12f, -.5f}, {.5f, 0, .5f});
    std::size_t deckTriangles = 0;
    float topArea = 0;
    for (std::size_t index = 0; index < bridge.indices.size(); index += 3) {
        const auto& a = bridge.vertices[bridge.indices[index]];
        const auto& b = bridge.vertices[bridge.indices[index + 1]];
        const auto& c = bridge.vertices[bridge.indices[index + 2]];
        if (a.position[1] == 0 && b.position[1] == 0 && c.position[1] == 0 && a.normal[1] > .99f) {
            ++deckTriangles;
            topArea += Cross(Sub(b.position, a.position), Sub(c.position, a.position))[1] * .5f;
        }
    }
    RequireEqual(deckTriangles, std::size_t{44}, "22 independent deck planks");
    Require(topArea > .90f && topArea < .98f, "plank gaps expose a small amount of space");
}

HOLLOW_TEST(RuralFenceAndPorch_RespectReusableExtentsAndHaveOpenRailings) {
    const auto fence = game::rural::MakeFenceSegment();
    RequireBounds(fence, {-.5f, 0, -.065f}, {.5f, 1, .065f});
    const auto porch = game::rural::MakePorchFrame();
    RequireBounds(porch, {-.5f, 0, -.5f}, {.5f, 1, .5f});
    // The shell's doorway is offset left of center. Both rails must leave that same
    // passage clear, rather than directing the player through a visible railing.
    for (const bool front : {false, true}) {
        for (const float x : {-.295f, -.20f, -.105f}) {
            Require(!CoversEnd(porch, x, .25f, front), "lower porch rails clear both ends of doorway passage");
            Require(!CoversEnd(porch, x, .46f, front), "upper porch rails clear both ends of doorway passage");
        }
        Require(CoversEnd(porch, 0, .25f, front), "lower rail continues to the right of the doorway");
        Require(CoversEnd(porch, -.38f, .46f, front), "upper rail continues to the left of the doorway");
    }
    bool hasCapRidge = false;
    for (const auto& vertex : fence.vertices) {
        hasCapRidge = hasCapRidge || (vertex.position[1] == 1 && std::abs(vertex.position[0]) > .4f);
    }
    Require(hasCapRidge, "fence posts have pitched caps");
}

int main(int argc, char** argv) {
    return hollow::test::RunAll("HollowRuralGeometryTests", argc, argv);
}
