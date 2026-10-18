// CPU-only checks of the hand-written geometry tables used by the demo scene. Faces must be
// wound clockwise as seen from outside (the renderer culls back faces), and the texture
// coordinates must map an image upright and unmirrored on every face.

#include "Game/CubeGeometry.h"
#include "Game/SceneGeometry.h"

#include "TestSupport.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <string>

using namespace hollow;
using namespace hollow::test;

namespace {

using Vec3 = std::array<float, 3>;

Vec3 Sub(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
float Length(const Vec3& v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
Vec3 Normalize(const Vec3& v) {
    const float length = Length(v);
    return {v[0] / length, v[1] / length, v[2] / length};
}
void RequireVec(const Vec3& actual, const Vec3& expected, float tolerance, const std::string& what) {
    for (std::size_t i = 0; i < 3; ++i) {
        RequireNear(actual[i], expected[i], tolerance, what + " component " + std::to_string(i));
    }
}

} // namespace

HOLLOW_TEST(Cube_FacesAreWoundOutwardWithUprightUnmirroredUvs) {
    const auto& vertices = game::CubeVertices;
    // Expected outward normals in table order: front -Z, back +Z, left -X, right +X, top +Y, bottom -Y.
    const std::array<Vec3, 6> normals{{{0, 0, -1}, {0, 0, 1}, {-1, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, -1, 0}}};
    for (std::size_t face = 0; face < 6; ++face) {
        const std::string name = "face " + std::to_string(face);
        const auto& tl = vertices[face * 4 + 0];
        const auto& tr = vertices[face * 4 + 1];
        const auto& br = vertices[face * 4 + 2];
        const auto& bl = vertices[face * 4 + 3];

        const Vec3 outward = Normalize(Cross(Sub(tr.position, tl.position), Sub(br.position, tl.position)));
        RequireVec(outward, normals[face], 1e-5f, name + ": clockwise winding gives the outward normal");

        Vec3 centroid{};
        for (std::size_t corner = 0; corner < 4; ++corner) {
            for (std::size_t axis = 0; axis < 3; ++axis) {
                centroid[axis] += vertices[face * 4 + corner].position[axis] * 0.25f;
            }
        }
        RequireVec(centroid, {normals[face][0] * 0.75f, normals[face][1] * 0.75f, normals[face][2] * 0.75f},
            1e-5f, name + ": face centroid lies on the outward side of the cube");

        // u runs along top-left -> top-right, v along top-left -> bottom-left.
        RequireEqual(tl.uv[0] == 0.0f && tl.uv[1] == 0.0f, true, name + ": top-left uv");
        RequireEqual(tr.uv[0] == 1.0f && tr.uv[1] == 0.0f, true, name + ": top-right uv");
        RequireEqual(br.uv[0] == 1.0f && br.uv[1] == 1.0f, true, name + ": bottom-right uv");
        RequireEqual(bl.uv[0] == 0.0f && bl.uv[1] == 1.0f, true, name + ": bottom-left uv");

        // Unmirrored: (u direction) x (v direction) points out of the face, like (right) x (down).
        const Vec3 uDirection = Sub(tr.position, tl.position);
        const Vec3 vDirection = Sub(bl.position, tl.position);
        RequireVec(Normalize(Cross(uDirection, vDirection)), normals[face], 1e-5f,
            name + ": uv mapping is not mirrored");
        if (face < 4) {
            RequireVec(Normalize(vDirection), {0, -1, 0}, 1e-5f, name + ": v increases downwards on side faces");
        }

        for (std::size_t corner = 1; corner < 4; ++corner) {
            Require(vertices[face * 4 + corner].color == tl.color, name + ": one color per face");
        }
    }
}

HOLLOW_TEST(Cube_IndicesFormTwelveOutwardTriangles) {
    const auto& vertices = game::CubeVertices;
    const auto& indices = game::CubeIndices;
    RequireEqual(indices.size(), std::size_t{36}, "twelve triangles");
    std::array<int, 24> uses{};
    for (std::size_t triangle = 0; triangle < 12; ++triangle) {
        const auto i0 = indices[triangle * 3 + 0];
        const auto i1 = indices[triangle * 3 + 1];
        const auto i2 = indices[triangle * 3 + 2];
        Require(i0 < 24 && i1 < 24 && i2 < 24, "index in range");
        ++uses[i0];
        ++uses[i1];
        ++uses[i2];
        // Both triangles of a face share the face's vertices: all three corners come from one face.
        Require(i0 / 4 == i1 / 4 && i1 / 4 == i2 / 4, "triangle stays within one face");
        const Vec3 normal = Normalize(Cross(Sub(vertices[i1].position, vertices[i0].position),
            Sub(vertices[i2].position, vertices[i0].position)));
        const std::array<Vec3, 6> expected{{{0, 0, -1}, {0, 0, 1}, {-1, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, -1, 0}}};
        RequireVec(normal, expected[i0 / 4], 1e-5f, "triangle " + std::to_string(triangle) + " faces outward");
    }
    for (const int count : uses) {
        Require(count >= 1, "every vertex is referenced");
    }
}

HOLLOW_TEST(Ground_IsAFacingUpTexturedQuadTiledEveryFourUnits) {
    const auto& v = game::GroundVertices;
    const auto& indices = game::GroundIndices;
    RequireEqual(v.size(), std::size_t{4}, "four vertices");
    RequireEqual(indices.size(), std::size_t{6}, "two triangles");
    for (std::size_t triangle = 0; triangle < 2; ++triangle) {
        const auto& a = v[indices[triangle * 3 + 0]];
        const auto& b = v[indices[triangle * 3 + 1]];
        const auto& c = v[indices[triangle * 3 + 2]];
        RequireVec(Normalize(Cross(Sub(b.position, a.position), Sub(c.position, a.position))),
            {0, 1, 0}, 1e-5f, "ground triangle " + std::to_string(triangle) + " faces up");
    }
    // 100 world units / 25 repeats = one texture tile every four units, and u grows with +x, v with -z
    // (down the screen when +z points up), which keeps the image upright and unmirrored from above.
    RequireNear(game::GroundTextureRepeat * 4.0f, 100.0f, 1e-6, "texture repeats every 4 units");
    RequireNear(v[2].uv[0] - v[1].uv[0], game::GroundTextureRepeat, 1e-6, "u spans the repeat along +x");
    RequireNear(v[0].uv[1] - v[1].uv[1], game::GroundTextureRepeat, 1e-6, "v spans the repeat along -z");
    RequireNear(v[1].uv[0], 0.0, 0.0, "top-left u");
    RequireNear(v[1].uv[1], 0.0, 0.0, "top-left v");
}

HOLLOW_TEST(Cube_VerticesCarryTheOutwardUnitNormalOfTheirFace) {
    const auto& vertices = game::CubeVertices;
    const std::array<Vec3, 6> normals{{{0, 0, -1}, {0, 0, 1}, {-1, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, -1, 0}}};
    for (std::size_t face = 0; face < 6; ++face) {
        for (std::size_t corner = 0; corner < 4; ++corner) {
            const ColoredVertex& vertex = vertices[face * 4 + corner];
            const std::string name = "face " + std::to_string(face) + " corner " + std::to_string(corner);
            RequireVec(vertex.normal, normals[face], 0.0f, name + ": per-face normal, so edges stay hard");
            RequireNear(Length(vertex.normal), 1.0, 1e-6, name + ": unit length");
            Require(HasUsableNormal(vertex), name + ": usable normal");
            // The normal points away from the cube center (the origin) on the face's side.
            RequireNear(vertex.position[0] * vertex.normal[0] + vertex.position[1] * vertex.normal[1]
                + vertex.position[2] * vertex.normal[2], 0.75, 1e-6, name + ": the face plane lies 0.75 out along the normal");
        }
    }
}

HOLLOW_TEST(Ground_VerticesCarryTheUpwardNormal) {
    for (std::size_t i = 0; i < game::GroundVertices.size(); ++i) {
        const ColoredVertex& vertex = game::GroundVertices[i];
        RequireVec(vertex.normal, {0, 1, 0}, 0.0f, "ground vertex " + std::to_string(i));
        Require(HasUsableNormal(vertex), "usable normal");
    }
}

int main(int argc, char** argv) {
    return hollow::test::RunAll("HollowGeometryTests", argc, argv);
}
