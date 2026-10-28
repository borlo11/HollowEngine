#include "Game/NatureGeometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <numbers>
#include <utility>

namespace hollow::game::nature {
namespace {

using Vec = std::array<float, 3>;
using Color = std::array<float, 4>;
constexpr float kPi = std::numbers::pi_v<float>;

Vec Add(const Vec& a, const Vec& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Vec Sub(const Vec& a, const Vec& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec Mul(const Vec& v, float s) { return {v[0] * s, v[1] * s, v[2] * s}; }
float Dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec Cross(const Vec& a, const Vec& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
Vec Normal(const Vec& v) {
    const float length = std::sqrt(Dot(v, v));
    return length > 1.0e-8f ? Mul(v, 1.0f / length) : Vec{0.0f, 1.0f, 0.0f};
}

// This fixed integer generator avoids implementation-dependent standard distribution results.
class Random {
public:
    explicit Random(std::uint32_t seed) : state_(seed ^ 0x9e3779b9u) {}
    float Unit() {
        state_ = state_ * 1664525u + 1013904223u;
        return static_cast<float>(state_ >> 8) * (1.0f / 16777216.0f);
    }
    float Range(float low, float high) { return low + (high - low) * Unit(); }
private:
    std::uint32_t state_;
};

Color Tint(const Color& color, float amount) {
    return {std::clamp(color[0] * amount, 0.0f, 1.0f), std::clamp(color[1] * amount, 0.0f, 1.0f),
        std::clamp(color[2] * amount, 0.0f, 1.0f), 1.0f};
}

void Triangle(MeshData& mesh, std::uint32_t a, std::uint32_t b, std::uint32_t c) {
    const Vec geometric = Cross(Sub(mesh.vertices[b].position, mesh.vertices[a].position),
        Sub(mesh.vertices[c].position, mesh.vertices[a].position));
    const Vec normal = Add(Add(mesh.vertices[a].normal, mesh.vertices[b].normal), mesh.vertices[c].normal);
    if (Dot(geometric, normal) < 0.0f) { std::swap(b, c); }
    mesh.indices.insert(mesh.indices.end(), {a, b, c});
}

void FlatTriangle(MeshData& mesh, const Vec& a, const Vec& b, const Vec& c,
        const Color& colorA, const Color& colorB, const Color& colorC) {
    const Vec normal = Normal(Cross(Sub(b, a), Sub(c, a)));
    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.emplace_back(a, colorA, std::array<float, 2>{0.0f, 1.0f}, normal);
    mesh.vertices.emplace_back(b, colorB, std::array<float, 2>{1.0f, 1.0f}, normal);
    mesh.vertices.emplace_back(c, colorC, std::array<float, 2>{0.5f, 0.0f}, normal);
    mesh.indices.insert(mesh.indices.end(), {first, first + 1, first + 2});
}

void Ellipsoid(MeshData& mesh, Random& random, const Vec& center, const Vec& radii,
        std::uint32_t sides, std::uint32_t stacks, float irregularity, const Color& color) {
    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
    const float phaseA = random.Range(0.0f, 2.0f * kPi);
    const float phaseB = random.Range(0.0f, 2.0f * kPi);
    auto vertex = [&](float phi, float theta, float u, float v) {
        const Vec sphere{std::sin(phi) * std::cos(theta), std::cos(phi), std::sin(phi) * std::sin(theta)};
        const float noise = 1.0f + irregularity * (0.54f * std::sin(3.0f * theta + phaseA) * std::sin(phi)
            + 0.30f * std::cos(5.0f * theta + 3.0f * phi + phaseB) * std::sin(phi)
            + 0.16f * std::cos(4.0f * phi + phaseB));
        const Vec point = Add(center, {sphere[0] * radii[0] * noise, sphere[1] * radii[1] * noise,
            sphere[2] * radii[2] * noise});
        const Vec normal = Normal({sphere[0] / radii[0], sphere[1] / radii[1], sphere[2] / radii[2]});
        const float shade = 0.94f + 0.08f * sphere[1] + 0.055f * std::sin(theta * 4.0f + phi * 7.0f + phaseA);
        mesh.vertices.emplace_back(point, Tint(color, shade), std::array<float, 2>{u, v}, normal);
    };
    // One pole per sector keeps its UV within that sector. A single pole at u=.5 would
    // stretch half the image over triangles near the texture seam, despite ring duplication.
    for (std::uint32_t side = 0; side < sides; ++side) {
        vertex(0.0f, 0.0f, (static_cast<float>(side) + 0.5f) / static_cast<float>(sides), 0.0f);
    }
    const std::uint32_t ringFirst = first + sides;
    const std::uint32_t stride = sides + 1;
    for (std::uint32_t row = 1; row < stacks; ++row) {
        const float v = static_cast<float>(row) / static_cast<float>(stacks);
        for (std::uint32_t side = 0; side <= sides; ++side) {
            const float u = static_cast<float>(side) / static_cast<float>(sides);
            // The closing vertex has exactly the same geometry, normal and color as u=0,
            // but u=1 makes the last sector interpolate across only its own texture interval.
            const float theta = side == sides ? 0.0f : u * 2.0f * kPi;
            vertex(v * kPi, theta, u, v);
        }
    }
    const auto bottom = static_cast<std::uint32_t>(mesh.vertices.size());
    for (std::uint32_t side = 0; side < sides; ++side) {
        vertex(kPi, 0.0f, (static_cast<float>(side) + 0.5f) / static_cast<float>(sides), 1.0f);
    }
    for (std::uint32_t side = 0; side < sides; ++side) {
        const std::uint32_t next = side + 1;
        Triangle(mesh, first + side, ringFirst + next, ringFirst + side);
        for (std::uint32_t row = 0; row + 2 < stacks; ++row) {
            const std::uint32_t upper = ringFirst + row * stride;
            const std::uint32_t lower = upper + stride;
            Triangle(mesh, upper + side, upper + next, lower + side);
            Triangle(mesh, upper + next, lower + next, lower + side);
        }
        const std::uint32_t last = ringFirst + (stacks - 2) * stride;
        Triangle(mesh, bottom + side, last + side, last + next);
    }
}

void LeafSprays(MeshData& mesh, Random& random, const Vec& center, const Vec& radii, const Color& color) {
    for (std::uint32_t leaf = 0; leaf < 60; ++leaf) {
        const float y = random.Range(-0.90f, 0.98f);
        const float angle = random.Range(0.0f, 2.0f * kPi);
        const float ring = std::sqrt(1.0f - y * y);
        const Vec radial{ring * std::cos(angle), y, ring * std::sin(angle)};
        const Vec point = Add(center, {radial[0] * radii[0] * 1.025f, radial[1] * radii[1] * 1.025f,
            radial[2] * radii[2] * 1.025f});
        const Vec outward = Normal({radial[0] / radii[0], radial[1] / radii[1], radial[2] / radii[2]});
        Vec tangent = Normal(Cross(outward, std::abs(outward[1]) > 0.93f ? Vec{1.0f, 0.0f, 0.0f} : Vec{0.0f, 1.0f, 0.0f}));
        const Vec crossTangent = Cross(outward, tangent);
        const float twist = random.Range(0.0f, 2.0f * kPi);
        tangent = Add(Mul(tangent, std::cos(twist)), Mul(crossTangent, std::sin(twist)));
        const Vec side = Cross(outward, tangent);
        const float halfLength = random.Range(0.055f, 0.11f);
        const float halfWidth = halfLength * random.Range(0.32f, 0.51f);
        const Vec tip = Add(point, Mul(tangent, halfLength));
        const Vec base = Add(point, Mul(tangent, -halfLength));
        const Vec left = Add(Add(point, Mul(side, halfWidth)), Mul(outward, halfWidth * 0.30f));
        const Vec right = Add(Add(point, Mul(side, -halfWidth)), Mul(outward, halfWidth * 0.30f));
        const Color leafColor = Tint(color, random.Range(0.86f, 1.06f));
        FlatTriangle(mesh, base, left, tip, leafColor, leafColor, leafColor);
        FlatTriangle(mesh, base, tip, right, leafColor, leafColor, leafColor);
        FlatTriangle(mesh, tip, left, base, leafColor, leafColor, leafColor);
        FlatTriangle(mesh, right, tip, base, leafColor, leafColor, leafColor);
    }
}

void TaperedBranch(MeshData& mesh, const Vec& start, const Vec& end, float baseRadius,
        float topRadius, std::uint32_t sides, const Color& color) {
    const Vec axis = Normal(Sub(end, start));
    const Vec tangent = Normal(Cross(axis, std::abs(axis[1]) > 0.95f ? Vec{1.0f, 0.0f, 0.0f} : Vec{0.0f, 1.0f, 0.0f}));
    const Vec bitangent = Cross(axis, tangent);
    const float length = std::sqrt(Dot(Sub(end, start), Sub(end, start)));
    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
    for (std::uint32_t ring = 0; ring < 3; ++ring) {
        const float v = static_cast<float>(ring) * 0.5f;
        const float radius = baseRadius + (topRadius - baseRadius) * v;
        const Vec center = Add(start, Mul(Sub(end, start), v));
        for (std::uint32_t side = 0; side < sides; ++side) {
            const float u = static_cast<float>(side) / static_cast<float>(sides);
            const float angle = u * 2.0f * kPi;
            const Vec radial = Add(Mul(tangent, std::cos(angle)), Mul(bitangent, std::sin(angle)));
            const float bark = 1.0f + 0.055f * std::sin(angle * 3.0f + v * 4.0f);
            const Vec normal = Normal(Add(radial, Mul(axis, (baseRadius - topRadius) / length)));
            mesh.vertices.emplace_back(Add(center, Mul(radial, radius * bark)), Tint(color, 0.88f + 0.12f * std::cos(angle)),
                std::array<float, 2>{u, 1.0f - v}, normal);
        }
    }
    for (std::uint32_t side = 0; side < sides; ++side) {
        const std::uint32_t next = (side + 1) % sides;
        for (std::uint32_t ring = 0; ring < 2; ++ring) {
            const std::uint32_t a = first + ring * sides;
            const std::uint32_t b = a + sides;
            Triangle(mesh, a + side, a + next, b + side);
            Triangle(mesh, a + next, b + next, b + side);
        }
        // Separate cap vertices preserve a sharp rim and correct cap lighting.
        const Vec a = mesh.vertices[first + side].position;
        const Vec b = mesh.vertices[first + next].position;
        const Vec c = mesh.vertices[first + 2 * sides + side].position;
        const Vec d = mesh.vertices[first + 2 * sides + next].position;
        if (Dot(Cross(Sub(a, start), Sub(b, start)), axis) < 0.0f) {
            FlatTriangle(mesh, start, a, b, color, color, color);
            FlatTriangle(mesh, end, d, c, color, color, color);
        } else {
            FlatTriangle(mesh, start, b, a, color, color, color);
            FlatTriangle(mesh, end, c, d, color, color, color);
        }
    }
}

} // namespace

MeshData MakeTrunk(std::uint32_t seed) {
    MeshData mesh;
    Random random(seed);
    const Color bark{0.87f, 0.82f, 0.74f, 1.0f};
    const float leanX = random.Range(-0.025f, 0.025f);
    const float leanZ = random.Range(-0.025f, 0.025f);
    TaperedBranch(mesh, {0.0f, 0.0f, 0.0f}, {leanX, 0.64f, leanZ}, 0.075f, 0.035f, 10, bark);
    TaperedBranch(mesh, {leanX, 0.64f, leanZ}, {leanX * 1.8f, 1.0f, leanZ * 1.8f}, 0.035f, 0.008f, 8, bark);
    const float rotation = random.Range(0.0f, 2.0f * kPi);
    for (std::uint32_t branch = 0; branch < 7; ++branch) {
        const float angle = rotation + static_cast<float>(branch) * 2.39996323f;
        const float height = 0.43f + static_cast<float>(branch) * 0.052f;
        const float reach = random.Range(0.20f, 0.33f);
        const Vec start{leanX * height, height, leanZ * height};
        const Vec elbow{std::cos(angle) * reach * 0.70f, height + 0.11f, std::sin(angle) * reach * 0.70f};
        const Vec tip{std::cos(angle) * reach, std::min(0.98f, height + random.Range(0.19f, 0.24f)), std::sin(angle) * reach};
        TaperedBranch(mesh, start, elbow, 0.024f, 0.014f, 8, Tint(bark, random.Range(0.95f, 1.05f)));
        TaperedBranch(mesh, elbow, tip, 0.014f, 0.0035f, 8, bark);
    }
    // Leaning circular end caps otherwise dip a few millimeters below the advertised root.
    const auto bounds = ComputeBounds(mesh.vertices);
    const float height = bounds.max.y - bounds.min.y;
    for (auto& vertex : mesh.vertices) {
        vertex.position[1] = (vertex.position[1] - bounds.min.y) / height;
        vertex.normal = Normal({vertex.normal[0], vertex.normal[1] * height, vertex.normal[2]});
    }
    return mesh;
}

MeshData MakeCanopy(std::uint32_t seed) {
    MeshData mesh;
    Random random(seed);
    const Color leaf{random.Range(0.78f, 0.86f), random.Range(0.86f, 0.94f), random.Range(0.68f, 0.77f), 1.0f};
    // Overlapping offset lobes break the outline into a rounded, uneven broadleaf crown.
    Ellipsoid(mesh, random, {0.0f, 0.10f, 0.0f}, {0.60f, 0.68f, 0.59f}, 14, 8, 0.10f, leaf);
    LeafSprays(mesh, random, {0.0f, 0.10f, 0.0f}, {0.60f, 0.68f, 0.59f}, leaf);
    const float phase = random.Range(0.0f, 2.0f * kPi);
    for (std::uint32_t lobe = 0; lobe < 9; ++lobe) {
        const float angle = phase + static_cast<float>(lobe) * 2.39996323f;
        const float ring = lobe < 6 ? 0.52f : 0.30f;
        const float y = lobe < 6 ? random.Range(-0.20f, 0.17f) : random.Range(0.27f, 0.40f);
        const Vec center{std::cos(angle) * ring, y, std::sin(angle) * ring};
        const Vec radii{random.Range(0.40f, 0.49f), random.Range(0.33f, 0.43f), random.Range(0.40f, 0.49f)};
        Ellipsoid(mesh, random, center, radii, 14, 8, 0.15f, Tint(leaf, random.Range(0.91f, 1.09f)));
        LeafSprays(mesh, random, center, radii, leaf);
    }
    return mesh;
}

MeshData MakeRock(std::uint32_t seed) {
    MeshData mesh;
    Random random(seed);
    Ellipsoid(mesh, random, {0.0f, 0.0f, 0.0f}, {0.96f, 0.58f, 0.88f}, 12, 7, 0.21f,
        {0.89f, 0.90f, 0.86f, 1.0f});
    // Bedrock fractures: flatten the underside and leave a broad, weathered upper shoulder.
    for (auto& vertex : mesh.vertices) {
        vertex.position[1] = std::max(vertex.position[1], -0.40f);
    }
    return mesh;
}

MeshData MakeGrassClump(std::uint32_t seed) {
    MeshData mesh;
    Random random(seed);
    for (std::uint32_t blade = 0; blade < 19; ++blade) {
        const float angle = random.Range(0.0f, 2.0f * kPi);
        const float baseAngle = random.Range(0.0f, 2.0f * kPi);
        const float radius = random.Range(0.02f, 0.30f);
        const float height = random.Range(0.37f, 1.0f);
        const float bend = random.Range(0.10f, 0.28f);
        const float width = random.Range(0.018f, 0.043f);
        const Vec base{std::cos(baseAngle) * radius, 0.0f, std::sin(baseAngle) * radius};
        const Vec side{-std::sin(angle), 0.0f, std::cos(angle)};
        const Vec middle = Add(base, {std::cos(angle) * bend * 0.30f, height * 0.57f, std::sin(angle) * bend * 0.30f});
        const Vec tip = Add(base, {std::cos(angle) * bend, height, std::sin(angle) * bend});
        const Vec left = Add(base, Mul(side, -width));
        const Vec right = Add(base, Mul(side, width));
        const Vec midLeft = Add(middle, Mul(side, -width * 0.62f));
        const Vec midRight = Add(middle, Mul(side, width * 0.62f));
        const Color root{0.22f, 0.27f, 0.12f, 1.0f};
        const Color top = Tint({0.45f, 0.49f, 0.24f, 1.0f}, random.Range(0.88f, 1.10f));
        // Explicit reverse faces keep opaque blades visible with ordinary back-face culling.
        FlatTriangle(mesh, left, right, midLeft, root, root, top);
        FlatTriangle(mesh, right, midRight, midLeft, root, top, top);
        FlatTriangle(mesh, midLeft, midRight, tip, top, top, top);
        FlatTriangle(mesh, midLeft, right, left, top, root, root);
        FlatTriangle(mesh, midLeft, midRight, right, top, top, root);
        FlatTriangle(mesh, tip, midRight, midLeft, top, top, top);
    }
    return mesh;
}

MeshData MakeBackdropRidge(std::uint32_t seed) {
    MeshData mesh;
    Random random(seed);
    const float phase = random.Range(0.0f, 2.0f * kPi);
    Ellipsoid(mesh, random, {0.0f, 0.4f, 0.0f}, {1.0f, 0.4f, 0.45f}, 40, 10, 0.0f,
        {0.29f, 0.36f, 0.34f, 1.0f});
    for (auto& vertex : mesh.vertices) {
        const float x = vertex.position[0];
        const float factor = 0.82f + 0.18f * std::sin(x * 5.0f + phase) + 0.11f * std::sin(x * 10.0f - phase);
        vertex.position[1] *= factor;
    }
    // Recompute normals after the crest deformation, preserving smooth mountain slopes.
    for (auto& vertex : mesh.vertices) { vertex.normal = {}; }
    for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
        auto& a = mesh.vertices[mesh.indices[i]];
        auto& b = mesh.vertices[mesh.indices[i + 1]];
        auto& c = mesh.vertices[mesh.indices[i + 2]];
        const Vec normal = Cross(Sub(b.position, a.position), Sub(c.position, a.position));
        a.normal = Add(a.normal, normal);
        b.normal = Add(b.normal, normal);
        c.normal = Add(c.normal, normal);
    }
    // UV seams and poles intentionally duplicate positions. Weld their accumulated normals
    // after deformation so smooth lighting does not introduce a visible crease at u=0/1.
    std::map<Vec, Vec> coincidentNormals;
    for (const auto& vertex : mesh.vertices) {
        coincidentNormals[vertex.position] = Add(coincidentNormals[vertex.position], vertex.normal);
    }
    for (auto& vertex : mesh.vertices) { vertex.normal = Normal(coincidentNormals[vertex.position]); }
    return mesh;
}

namespace {

struct CrownLobe { Vec center; Vec radii; };

// Different height distributions and branch angles give each species its own silhouette.
// All values are fractions of the complete tree, so trunks and crowns cannot drift apart.
std::array<CrownLobe, 7> CrownProfile(TreeSpecies species) {
    switch (species) {
    case TreeSpecies::Oak:
        return {{{{0,.52f,0},{.30f,.23f,.29f}}, {{-.22f,.50f,.02f},{.22f,.19f,.21f}},
            {{.21f,.53f,-.03f},{.24f,.22f,.21f}}, {{-.08f,.72f,-.09f},{.23f,.14f,.20f}},
            {{.05f,.57f,.22f},{.22f,.18f,.23f}}, {{-.03f,.58f,-.23f},{.24f,.20f,.19f}},
            {{.20f,.66f,.13f},{.19f,.16f,.18f}}}};
    case TreeSpecies::Maple:
        return {{{{0,.57f,0},{.27f,.24f,.26f}}, {{-.17f,.48f,.03f},{.21f,.19f,.20f}},
            {{.18f,.52f,-.03f},{.22f,.21f,.21f}}, {{-.02f,.74f,-.04f},{.17f,.12f,.17f}},
            {{.05f,.56f,.18f},{.20f,.20f,.19f}}, {{-.05f,.58f,-.18f},{.21f,.19f,.17f}},
            {{.08f,.68f,.10f},{.17f,.15f,.17f}}}};
    case TreeSpecies::Beech:
        return {{{{0,.54f,0},{.25f,.28f,.24f}}, {{-.16f,.42f,.02f},{.21f,.22f,.20f}},
            {{.16f,.48f,-.05f},{.21f,.24f,.18f}}, {{-.02f,.73f,-.03f},{.17f,.13f,.17f}},
            {{.02f,.49f,.18f},{.20f,.24f,.19f}}, {{-.04f,.57f,-.17f},{.21f,.22f,.18f}},
            {{.10f,.64f,.10f},{.18f,.18f,.16f}}}};
    case TreeSpecies::Birch:
        return {{{{-.07f,.56f,0},{.15f,.23f,.15f}}, {{.12f,.55f,.03f},{.15f,.23f,.15f}},
            {{-.14f,.44f,-.04f},{.14f,.19f,.14f}}, {{-.06f,.75f,-.01f},{.12f,.11f,.12f}},
            {{.12f,.70f,.04f},{.12f,.14f,.12f}}, {{.04f,.46f,-.12f},{.15f,.20f,.13f}},
            {{-.01f,.53f,.13f},{.16f,.20f,.14f}}}};
    case TreeSpecies::Hemlock:
        return {{{{0,.83f,0},{.09f,.17f,.09f}}, {{.015f,.69f,.01f},{.15f,.14f,.15f}},
            {{-.01f,.56f,-.01f},{.21f,.14f,.20f}}, {{.01f,.43f,0},{.26f,.14f,.25f}},
            {{0,.31f,.01f},{.30f,.13f,.29f}}, {{-.015f,.22f,-.01f},{.31f,.11f,.30f}},
            {{0,.14f,0},{.25f,.08f,.24f}}}};
    }
    return {};
}

void SprayCard(MeshData& mesh, const Vec& center, const Vec& outward, float halfWidth,
        float halfHeight, float twist, const Color& color) {
    const Vec reference = std::abs(outward[1]) > .92f ? Vec{1,0,0} : Vec{0,1,0};
    const Vec first = Normal(Cross(reference, outward));
    const Vec second = Normal(Cross(outward, first));
    const Vec right = Mul(Add(Mul(first,std::cos(twist)),Mul(second,std::sin(twist))),halfWidth);
    const Vec up = Mul(Add(Mul(second,std::cos(twist)),Mul(first,-std::sin(twist))),halfHeight);
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    // Gently tilted normals soften the otherwise flat card lighting while retaining
    // agreement with winding. The material handles back-face normal reversal.
    for (unsigned corner=0; corner<4; ++corner) {
        const float sx = corner==0 || corner==3 ? -1.0f : 1.0f;
        const float sy = corner<2 ? -1.0f : 1.0f;
        const Vec position = Add(center,Add(Mul(right,sx),Mul(up,sy)));
        const Vec normal = Normal(Add(outward,Add(Mul(Normal(right),sx*.18f),Mul(Normal(up),sy*.18f))));
        mesh.vertices.emplace_back(position,color,std::array<float,2>{sx<0?0.0f:1.0f,sy>0?0.0f:1.0f},normal);
    }
    Triangle(mesh,base,base+1,base+2);
    Triangle(mesh,base,base+2,base+3);
}

void NormalizeTreeHeight(MeshData& mesh) {
    const auto bounds=ComputeBounds(mesh.vertices);
    // Foliage cards may dip a few millimetres below the root or cross the one-metre silhouette.
    // Lift the whole crown back onto the ground and then lower it as one piece, so the trunk and
    // crown keep sharing complete-tree coordinates and the crown still overlaps the branches.
    const float lift=std::max(0.0f,-bounds.min.y);
    const float top=bounds.max.y+lift;
    const float scale=top>1.0f?.97f/top:1.0f;
    if (lift>0.0f || scale<1.0f) {
        for (auto& v:mesh.vertices) {
            v.position[1]=(v.position[1]+lift)*scale;
            v.normal=Normal({v.normal[0],v.normal[1]/scale,v.normal[2]});
        }
    }
}

void ConiferTier(MeshData& mesh, const Vec& center, float radius, float height,
        unsigned sides, float phase, const Color& color) {
    for (unsigned side=0;side<sides;++side) {
        const float a=phase+static_cast<float>(side)*2*kPi/static_cast<float>(sides);
        const float b=phase+static_cast<float>(side+1)*2*kPi/static_cast<float>(sides);
        const Vec left=Add(center,{std::cos(a)*radius,0,std::sin(a)*radius});
        const Vec right=Add(center,{std::cos(b)*radius,0,std::sin(b)*radius});
        const Vec tip=Add(center,{.01f,height,-.005f});
        FlatTriangle(mesh,left,tip,right,Tint(color,.91f),color,Tint(color,.95f));
        FlatTriangle(mesh,right,center,left,Tint(color,.78f),Tint(color,.78f),Tint(color,.78f));
    }
}

} // namespace

MeshData MakeTreeTrunk(TreeSpecies species, VegetationLod lod, std::uint32_t seed) {
    MeshData mesh;
    Random random(seed);
    Color bark = species==TreeSpecies::Birch ? Color{.90f,.91f,.84f,1} : Color{.78f,.75f,.67f,1};
    const unsigned sides=lod==VegetationLod::Near?8u:lod==VegetationLod::Mid?5u:3u;
    const Vec tip{random.Range(-.015f,.015f),.94f,random.Range(-.015f,.015f)};
    const float radius=species==TreeSpecies::Oak?.023f:species==TreeSpecies::Birch?.013f:.018f;
    TaperedBranch(mesh,{0,0,0},tip,radius,.0035f,sides,bark);
    const unsigned branches=lod==VegetationLod::Near?7u:lod==VegetationLod::Mid?2u:0u;
    const auto profile=CrownProfile(species);
    for (unsigned branch=0;branch<branches;++branch) {
        const auto& lobe=profile[(branch+1)%profile.size()];
        const float branchHeight=species==TreeSpecies::Hemlock?lobe.center[1]-.06f:.34f+static_cast<float>(branch)*.045f;
        const Vec end=Add(lobe.center,{0,-lobe.radii[1]*.4f,0});
        const float reach=std::hypot(end[0],end[2]);
        const Vec start{tip[0]*branchHeight,branchHeight,tip[2]*branchHeight};
        const Vec elbow{end[0]*.53f,branchHeight+(end[1]-branchHeight)*.55f,end[2]*.53f};
        if (lod==VegetationLod::Near && reach>.06f) {
            TaperedBranch(mesh,start,elbow,radius*.5f,.006f,5,bark);
            TaperedBranch(mesh,elbow,end,.006f,.0015f,4,bark);
        } else {
            TaperedBranch(mesh,start,end,radius*.4f,.002f,4,bark);
        }
    }
    // Birch's characteristic split stem remains geometry at every useful distance.
    if (species==TreeSpecies::Birch && lod!=VegetationLod::Far) {
        TaperedBranch(mesh,{.01f,.08f,0},{.12f,.84f,.03f},.012f,.003f,sides,Tint(bark,.95f));
    }
    const auto bounds=ComputeBounds(mesh.vertices);
    for (auto& v:mesh.vertices) v.position[1]-=bounds.min.y;
    return mesh;
}

MeshData MakeTreeFoliage(TreeSpecies species, VegetationLod lod, std::uint32_t seed) {
    MeshData mesh;
    Random random(seed);
    const auto profile=CrownProfile(species);
    const Color leaf=species==TreeSpecies::Hemlock?Color{.76f,.84f,.78f,1}:Color{.92f,.96f,.85f,1};
    if (lod==VegetationLod::Near) {
        // A branch spray already contains several leaves. Its dimensions correspond to
        // approximately 0.8..1.5m at a 10m tree, retaining readable gaps between branches.
        const unsigned cards=species==TreeSpecies::Birch?168u:species==TreeSpecies::Hemlock?210u:224u;
        for (unsigned card=0;card<cards;++card) {
            const auto& lobe=profile[card%profile.size()];
            const float y=random.Range(-.92f,.96f);
            const float angle=random.Range(0,2*kPi);
            const float ring=std::sqrt(1-y*y);
            const Vec radial{ring*std::cos(angle),y,ring*std::sin(angle)};
            const float interior=card%5==0?.52f:random.Range(.79f,1.0f);
            const Vec center=Add(lobe.center,{radial[0]*lobe.radii[0]*interior,
                radial[1]*lobe.radii[1]*interior,radial[2]*lobe.radii[2]*interior});
            const Vec outward=Normal({radial[0],radial[1]*.55f+.3f,radial[2]});
            const float size=species==TreeSpecies::Birch?.053f:species==TreeSpecies::Hemlock?.066f:.075f;
            SprayCard(mesh,center,outward,size*random.Range(.75f,1.2f),size*.80f,
                random.Range(0,2*kPi),Tint(leaf,random.Range(.89f,1.02f)));
        }
    } else if (species==TreeSpecies::Hemlock) {
        const unsigned tiers=lod==VegetationLod::Mid?6u:4u;
        const unsigned sides=lod==VegetationLod::Mid?8u:5u;
        for (unsigned i=0;i<tiers;++i) {
            const float t=static_cast<float>(i)/static_cast<float>(tiers);
            ConiferTier(mesh,{.01f*std::sin(t*12),.13f+t*.65f,0},.31f*(1-t)+.035f,
                lod==VegetationLod::Far?.36f:.30f,sides,random.Range(0,2*kPi),Tint(leaf,.88f+t*.1f));
        }
    } else {
        const unsigned count=lod==VegetationLod::Mid?7u:3u;
        constexpr std::array<unsigned,3> farLobes{0u,3u,6u};
        for (unsigned i=0;i<count;++i) {
            const auto& lobe=profile[lod==VegetationLod::Mid?i:farLobes[i]];
            // Keep the authored species profile, but let the shared mid/far silhouette breathe
            // slightly per seed. This breaks repeated crown outlines without adding triangles.
            const float widthJitter=random.Range(.94f,1.06f);
            const float depthJitter=random.Range(.94f,1.06f);
            const Vec center{lobe.center[0]+random.Range(-.018f,.018f),lobe.center[1],
                lobe.center[2]+random.Range(-.018f,.018f)};
            Vec radii{lobe.radii[0]*widthJitter,lobe.radii[1],lobe.radii[2]*depthJitter};
            if (lod==VegetationLod::Far) { radii=Mul(radii,1.30f); }
            Ellipsoid(mesh,random,center,radii,lod==VegetationLod::Mid?8u:5u,
                lod==VegetationLod::Mid?4u:3u,.08f,Tint(leaf,random.Range(.87f,1.01f)));
        }
    }
    NormalizeTreeHeight(mesh);
    return mesh;
}

MeshData MakeFern(std::uint32_t seed) {
    MeshData mesh;
    Random random(seed);
    for (unsigned frond=0;frond<7;++frond) {
        const float angle=static_cast<float>(frond)*2.39996323f+random.Range(-.16f,.16f);
        const Vec direction{std::cos(angle),0,std::sin(angle)};
        const Vec side{-direction[2],0,direction[0]};
        const float height=random.Range(.65f,1.0f);
        Vec previous{0,0,0};
        for (unsigned pair=0;pair<7;++pair) {
            const float t=.12f+static_cast<float>(pair)*.115f;
            const Vec base=Add(Mul(direction,t*.66f),{0,std::sin(t*2.0f)*height,0});
            const float width=(1-t)*.19f;
            const Vec aStem=Add(previous,Mul(side,-.008f));
            const Vec bStem=Add(previous,Mul(side,.008f));
            const Vec cStem=Add(base,Mul(side,-.005f));
            const Vec dStem=Add(base,Mul(side,.005f));
            const Color stem{.37f,.43f,.22f,1};
            FlatTriangle(mesh,aStem,cStem,bStem,stem,stem,stem);
            FlatTriangle(mesh,bStem,cStem,dStem,stem,stem,stem);
            FlatTriangle(mesh,bStem,cStem,aStem,stem,stem,stem);
            FlatTriangle(mesh,dStem,cStem,bStem,stem,stem,stem);
            previous=base;
            for (float sign:{-1.0f,1.0f}) {
                const Vec tip=Add(base,Add(Mul(side,sign*width),Mul(direction,.10f)));
                const Vec a=Add(base,Mul(direction,-.035f));
                const Vec b=Add(base,Mul(direction,.055f));
                const Color color=Tint({.39f,.49f,.27f,1},random.Range(.87f,1.05f));
                FlatTriangle(mesh,a,tip,b,color,color,color);
                FlatTriangle(mesh,b,tip,a,color,color,color);
            }
        }
    }
    return mesh;
}

MeshData MakeForestCluster(std::uint32_t seed) {
    MeshData mesh;
    Random random(seed);
    // Layered crowns form a distant wooded mass. Variant seeds intentionally create gaps and
    // asymmetric shoulders, avoiding the repeated spherical silhouette without changing budget.
    for (unsigned crown=0;crown<40;++crown) {
        const float angle=static_cast<float>(crown)*2.39996323f;
        const float radius=std::sqrt(static_cast<float>(crown)/39.0f);
        const float x=std::cos(angle)*radius*14.0f+random.Range(-1.5f,1.5f);
        const float z=std::sin(angle)*radius*12.0f+random.Range(-1.5f,1.5f);
        const float height=random.Range(7.0f,16.0f);
        const Color color{random.Range(.38f,.45f),random.Range(.46f,.53f),random.Range(.35f,.42f),1};
        const float shoulder=(crown%5==0)?1.22f:1.0f;
        Ellipsoid(mesh,random,{x,height*.48f,z},{random.Range(3.0f,4.8f)*shoulder,height*.52f,random.Range(2.7f,4.4f)},
            5,3,.11f,color);
    }
    return mesh;
}

} // namespace hollow::game::nature
