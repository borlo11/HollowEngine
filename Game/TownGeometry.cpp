#include "Game/TownGeometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>

namespace hollow::game::town {
namespace {
using Point = std::array<float, 3>;
using Color = std::array<float, 4>;

Point Sub(const Point& a, const Point& b) { return {a[0]-b[0], a[1]-b[1], a[2]-b[2]}; }
Point Cross(const Point& a, const Point& b) {
    return {a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]};
}
Point Unit(Point value) {
    const float length = std::sqrt(value[0]*value[0]+value[1]*value[1]+value[2]*value[2]);
    for (float& component : value) component /= length;
    return value;
}
std::array<float, 2> Uv(const Point& p, const Point& n) {
    if (std::abs(n[1]) > .7f) return {p[0]*4, -p[2]*4};
    if (std::abs(n[2]) > .7f) return {(n[2] < 0 ? p[0] : -p[0])*4, -p[1]*4};
    return {(n[0] < 0 ? -p[2] : p[2])*4, -p[1]*4};
}
void Quad(MeshData& mesh, const Point& a, const Point& b, const Point& c, const Point& d,
        const Color& color) {
    const auto normal = Unit(Cross(Sub(b,a),Sub(c,a)));
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (const auto& p : {a,b,c,d}) mesh.vertices.emplace_back(p,color,Uv(p,normal),normal);
    for (const auto index : {0u,1u,2u,0u,2u,3u}) mesh.indices.push_back(base+index);
}
void Triangle(MeshData& mesh, const Point& a, const Point& b, const Point& c, const Color& color) {
    const auto normal = Unit(Cross(Sub(b,a),Sub(c,a)));
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (const auto& p : {a,b,c}) mesh.vertices.emplace_back(p,color,Uv(p,normal),normal);
    mesh.indices.insert(mesh.indices.end(), {base,base+1,base+2});
}
void Box(MeshData& mesh, const Point& low, const Point& high, const Color& color) {
    const auto [x0,y0,z0] = low; const auto [x1,y1,z1] = high;
    Quad(mesh,{x0,y1,z0},{x1,y1,z0},{x1,y0,z0},{x0,y0,z0},color);
    Quad(mesh,{x1,y1,z1},{x0,y1,z1},{x0,y0,z1},{x1,y0,z1},color);
    Quad(mesh,{x0,y1,z1},{x0,y1,z0},{x0,y0,z0},{x0,y0,z1},color);
    Quad(mesh,{x1,y1,z0},{x1,y1,z1},{x1,y0,z1},{x1,y0,z0},color);
    Quad(mesh,{x0,y1,z0},{x0,y1,z1},{x1,y1,z1},{x1,y1,z0},color);
    Quad(mesh,{x0,y0,z1},{x0,y0,z0},{x1,y0,z0},{x1,y0,z1},color);
}
constexpr Color kStone{.89f,.87f,.82f,1};
constexpr Color kTrim{.72f,.73f,.68f,1};
constexpr Color kSteel{.30f,.34f,.33f,1};

// Horizontal masonry courses: UVs never restart at course or doorway edges.
void Facade(MeshData& mesh, float x0, float x1, float y0, float y1) {
    int ordinal = static_cast<int>(y0*20);
    for (float y=y0; y<y1-.00001f; y+=.05f,++ordinal) {
        const float top = std::min(y+.05f,y1);
        const float relief = ordinal%3 == 0 ? .0015f : 0;
        const float shade = .89f + static_cast<float>(ordinal%4)*.025f;
        Box(mesh,{x0,y,-.5f+relief},{x1,top,-.47f},{shade,shade*.97f,shade*.94f,1});
    }
}

// Closed tapered circular section, axis Y. Smooth side normals, hard end caps.
void Cylinder(MeshData& mesh, const Point& base, float height, float r0, float r1, const Color& color,
        int sides = 12) {
    for (int side=0; side<sides; ++side) {
        const float a = static_cast<float>(side)*2*std::numbers::pi_v<float>/static_cast<float>(sides);
        const float b = static_cast<float>(side+1)*2*std::numbers::pi_v<float>/static_cast<float>(sides);
        const Point p0{base[0]+r0*std::cos(a),base[1],base[2]+r0*std::sin(a)};
        const Point p1{base[0]+r1*std::cos(a),base[1]+height,base[2]+r1*std::sin(a)};
        const Point p2{base[0]+r1*std::cos(b),base[1]+height,base[2]+r1*std::sin(b)};
        const Point p3{base[0]+r0*std::cos(b),base[1],base[2]+r0*std::sin(b)};
        Quad(mesh,p0,p1,p2,p3,color);
        if (r0 > 0) Triangle(mesh,base,p0,p3,color);
        if (r1 > 0) Triangle(mesh,{base[0],base[1]+height,base[2]},p2,p1,color);
    }
}
} // namespace

Result<void> ApplyMetreUvs(MeshData& mesh, DirectX::XMFLOAT3 scale, float tileMetres) {
    const std::array<double,3> scaling{scale.x,scale.y,scale.z};
    for (const double value:scaling) {
        if (!std::isfinite(value) || value==0)
            return MakeError(ErrorCode::InvalidArgument,"Meter UV mapping needs finite nonzero object scales.");
    }
    if (!std::isfinite(tileMetres) || tileMetres<=0)
        return MakeError(ErrorCode::InvalidArgument,"Meter UV mapping needs a finite positive tile size.");
    std::vector<std::array<float,2>> mapped;
    mapped.reserve(mesh.vertices.size());
    for (const auto& vertex:mesh.vertices) {
        std::array<double,3> p{},n{};
        for (std::size_t axis=0;axis<3;++axis) {
            if (!std::isfinite(vertex.position[axis]) || !std::isfinite(vertex.normal[axis]))
                return MakeError(ErrorCode::InvalidArgument,"Meter UV projection needs finite mesh positions and normals.");
            p[axis]=static_cast<double>(vertex.position[axis])*scaling[axis]/tileMetres;
            n[axis]=static_cast<double>(vertex.normal[axis])/scaling[axis];
        }
        std::array<double,2> uv{};
        if (std::abs(n[1])>=std::abs(n[0]) && std::abs(n[1])>=std::abs(n[2])) {
            uv={p[0],-p[2]};
        } else if (std::abs(n[2])>=std::abs(n[0])) {
            uv={n[2]<0?p[0]:-p[0],-p[1]};
        } else {
            uv={n[0]<0?-p[2]:p[2],-p[1]};
        }
        constexpr double limit=std::numeric_limits<float>::max();
        if (!std::isfinite(uv[0]) || !std::isfinite(uv[1]) || std::abs(uv[0])>limit || std::abs(uv[1])>limit)
            return MakeError(ErrorCode::OutOfRange,"Meter UV projection exceeds the finite texture-coordinate range.");
        mapped.push_back({static_cast<float>(uv[0]),static_cast<float>(uv[1])});
    }
    for (std::size_t i=0;i<mapped.size();++i) mesh.vertices[i].uv=mapped[i];
    return {};
}

MeshData MakeStorefrontShell() {
    MeshData mesh;
    // Full side and rear walls; the front is assembled around its real openings.
    Box(mesh,{-.5f,0,-.47f},{-.47f,1,.5f},kStone);
    Box(mesh,{.47f,0,-.47f},{.5f,1,.5f},kStone);
    Box(mesh,{-.47f,0,.47f},{.47f,1,.5f},kStone);
    Box(mesh,{-.47f,0,-.47f},{.47f,.008f,.47f},kStone);
    Facade(mesh,-.5f,-.43f,0,1); Facade(mesh,.43f,.5f,0,1);
    Facade(mesh,-.13f,-.085f,0,1); Facade(mesh,.085f,.13f,0,1);
    Facade(mesh,-.43f,-.13f,0,.22f); Facade(mesh,.13f,.43f,0,.22f);
    Facade(mesh,-.43f,-.13f,.70f,1); Facade(mesh,.13f,.43f,.70f,1);
    Facade(mesh,-.085f,.085f,.72f,1);
    // Stone sills and lintels are recessed inside the unit footprint.
    for (float x : {-.28f,.28f}) {
        Box(mesh,{x-.15f,.208f,-.5f},{x+.15f,.22f,-.455f},kTrim);
        Box(mesh,{x-.15f,.70f,-.5f},{x+.15f,.716f,-.455f},kTrim);
    }
    // Cornice projection reads clearly without exceeding a reusable unit tile.
    Box(mesh,{-.5f,.91f,-.5f},{.5f,.93f,-.455f},kTrim);
    Box(mesh,{-.5f,.976f,-.5f},{.5f,1,-.445f},kTrim);
    return mesh;
}

MeshData MakeStorefrontGlazing() {
    MeshData mesh;
    constexpr Color glass{.38f,.48f,.49f,1};
    constexpr Color frame{.82f,.85f,.82f,1};
    for (float x : {-.28f,.28f}) {
        Box(mesh,{x-.146f,.224f,-.477f},{x+.146f,.696f,-.473f},glass);
        for (float edge : {x-.147f,x+.147f})
            Box(mesh,{edge-.003f,.22f,-.488f},{edge+.003f,.70f,-.467f},frame);
        Box(mesh,{x-.15f,.457f,-.488f},{x+.15f,.465f,-.467f},frame);
        Box(mesh,{x-.003f,.22f,-.488f},{x+.003f,.70f,-.467f},frame);
    }
    return mesh;
}

MeshData MakeShopAwning() {
    MeshData mesh;
    constexpr int stripes = 16;
    for (int stripe=0; stripe<stripes; ++stripe) {
        const float x0 = -.5f+static_cast<float>(stripe)/static_cast<float>(stripes);
        const float x1 = -.5f+static_cast<float>(stripe+1)/static_cast<float>(stripes);
        const Color tint = stripe%2 == 0 ? Color{.94f,.91f,.78f,1} : Color{.29f,.40f,.35f,1};
        const float bottom = stripe%2 == 0 ? 0 : .008f;
        Quad(mesh,{x0,.10f,-.5f},{x0,.22f,.5f},{x1,.22f,.5f},{x1,.10f,-.5f},tint);
        Quad(mesh,{x0,.212f,.5f},{x0,.092f,-.5f},{x1,.092f,-.5f},{x1,.212f,.5f},tint);
        Quad(mesh,{x0,.10f,-.5f},{x1,.10f,-.5f},{x1,bottom,-.5f},{x0,bottom,-.5f},tint);
        Quad(mesh,{x1,.10f,-.494f},{x0,.10f,-.494f},{x0,bottom,-.494f},{x1,bottom,-.494f},tint);
    }
    // Triangular canvas end caps and steel back fixing rod.
    Triangle(mesh,{-.5f,.10f,-.5f},{-.5f,.22f,.5f},{-.5f,.10f,.5f},kTrim);
    Triangle(mesh,{.5f,.10f,.5f},{.5f,.22f,.5f},{.5f,.10f,-.5f},kTrim);
    Box(mesh,{-.5f,.198f,.475f},{.5f,.22f,.5f},kSteel);
    return mesh;
}

MeshData MakeStreetLamp() {
    MeshData mesh;
    Cylinder(mesh,{0,0,0},.12f,.22f,.18f,kSteel);
    Cylinder(mesh,{0,.12f,0},.38f,.14f,.085f,kSteel);
    Cylinder(mesh,{0,.5f,0},4.20f,.062f,.044f,kSteel);
    // Curved swan neck uses a strip of octagonal rings, tangent to its centerline.
    constexpr int sections=10, sides=8;
    constexpr float radius=.46f, tube=.039f;
    for (int segment=0; segment<sections; ++segment) {
        const float a=static_cast<float>(segment)*std::numbers::pi_v<float>/static_cast<float>(sections);
        const float b=static_cast<float>(segment+1)*std::numbers::pi_v<float>/static_cast<float>(sections);
        const auto ringPoint=[](float arc, float angle) -> Point {
            const float radial=tube*std::cos(angle);
            return {tube*std::sin(angle),4.70f+(radius+radial)*std::sin(arc),
                -.46f+(radius+radial)*std::cos(arc)};
        };
        for (int side=0; side<sides; ++side) {
            const float u=static_cast<float>(side)*2*std::numbers::pi_v<float>/static_cast<float>(sides);
            const float v=static_cast<float>(side+1)*2*std::numbers::pi_v<float>/static_cast<float>(sides);
            Quad(mesh,ringPoint(a,u),ringPoint(a,v),ringPoint(b,v),ringPoint(b,u),kSteel);
        }
    }
    // Cast-metal downlight with a chamfered lens instead of a cube on a stick.
    Cylinder(mesh,{0,4.56f,-.92f},.11f,.28f,.12f,kSteel,16);
    Cylinder(mesh,{0,4.544f,-.92f},.016f,.235f,.235f,{1,.92f,.68f,1},16);
    Cylinder(mesh,{0,5.18f,-.46f},.07f,.055f,.035f,kSteel);
    return mesh;
}
} // namespace hollow::game::town
