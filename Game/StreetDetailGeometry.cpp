#include "Game/StreetDetailGeometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <span>
#include <vector>

namespace hollow::game::street {
namespace {
using Point=std::array<float,3>;
using Color=std::array<float,4>;
using Point2=std::array<float,2>;
constexpr Color kSteel{.65f,.68f,.65f,1};
constexpr Color kWood{.81f,.78f,.69f,1};
constexpr Color kWhite{1,1,1,1};

Point Sub(Point a,Point b) { return {a[0]-b[0],a[1]-b[1],a[2]-b[2]}; }
Point Cross(Point a,Point b) {
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
Point Normal(Point a,Point b,Point c) {
    auto n=Cross(Sub(b,a),Sub(c,a));
    const float length=std::sqrt(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
    for (float& v:n) v/=length;
    return n;
}
Point2 MetricUv(Point p,Point n) {
    if (std::abs(n[1])>.7f) return {p[0],-p[2]};
    if (std::abs(n[2])>.7f) return {n[2]<0?p[0]:-p[0],-p[1]};
    return {n[0]<0?-p[2]:p[2],-p[1]};
}
void Tri(MeshData& mesh,Point a,Point b,Point c,Color color) {
    const auto n=Normal(a,b,c);
    const auto start=static_cast<std::uint32_t>(mesh.vertices.size());
    for (const Point p:{a,b,c}) mesh.vertices.emplace_back(p,color,MetricUv(p,n),n);
    mesh.indices.insert(mesh.indices.end(),{start,start+1,start+2});
}
void Quad(MeshData& mesh,Point a,Point b,Point c,Point d,Color color) {
    const auto n=Normal(a,b,c);
    const auto start=static_cast<std::uint32_t>(mesh.vertices.size());
    for (const Point p:{a,b,c,d}) mesh.vertices.emplace_back(p,color,MetricUv(p,n),n);
    mesh.indices.insert(mesh.indices.end(),{start,start+1,start+2,start,start+2,start+3});
}
void Box(MeshData& mesh,Point lo,Point hi,Color color) {
    const auto [x0,y0,z0]=lo; const auto [x1,y1,z1]=hi;
    Quad(mesh,{x0,y1,z0},{x1,y1,z0},{x1,y0,z0},{x0,y0,z0},color);
    Quad(mesh,{x1,y1,z1},{x0,y1,z1},{x0,y0,z1},{x1,y0,z1},color);
    Quad(mesh,{x0,y1,z1},{x0,y1,z0},{x0,y0,z0},{x0,y0,z1},color);
    Quad(mesh,{x1,y1,z0},{x1,y1,z1},{x1,y0,z1},{x1,y0,z0},color);
    Quad(mesh,{x0,y1,z0},{x0,y1,z1},{x1,y1,z1},{x1,y1,z0},color);
    Quad(mesh,{x0,y0,z1},{x0,y0,z0},{x1,y0,z0},{x1,y0,z1},color);
}
// The polygon is clockwise in XY when viewed from -Z. Its center must
// lie inside every edge, true for these convex octagons and chamfered boards.
void Prism(MeshData& mesh,std::span<const Point2> polygon,float z0,float z1,Color color) {
    Point2 center{};
    for (const auto p:polygon) { center[0]+=p[0]; center[1]+=p[1]; }
    center[0]/=static_cast<float>(polygon.size());
    center[1]/=static_cast<float>(polygon.size());
    for (std::size_t i=0;i<polygon.size();++i) {
        const auto a=polygon[i],b=polygon[(i+1)%polygon.size()];
        Tri(mesh,{center[0],center[1],z0},{a[0],a[1],z0},{b[0],b[1],z0},color);
        Tri(mesh,{center[0],center[1],z1},{b[0],b[1],z1},{a[0],a[1],z1},color);
        Quad(mesh,{a[0],a[1],z0},{a[0],a[1],z1},
            {b[0],b[1],z1},{b[0],b[1],z0},color);
    }
}
void Cylinder(MeshData& mesh,float height,float radius,float z,Color color) {
    constexpr int sides=12;
    for (int i=0;i<sides;++i) {
        const float a=static_cast<float>(i)*2*std::numbers::pi_v<float>/sides;
        const float b=static_cast<float>(i+1)*2*std::numbers::pi_v<float>/sides;
        const Point p0{radius*std::cos(a),0,z+radius*std::sin(a)};
        const Point p1{p0[0],height,p0[2]};
        const Point p2{radius*std::cos(b),height,z+radius*std::sin(b)};
        const Point p3{p2[0],0,p2[2]};
        Quad(mesh,p0,p1,p2,p3,color);
        Tri(mesh,{0,0,z},p0,p3,color);
        Tri(mesh,{0,height,z},p2,p1,color);
    }
}
bool InRange(float value,float min,float max) {
    return std::isfinite(value) && value>=min && value<=max;
}
float Random(std::uint32_t& seed) {
    seed=seed*1664525u+1013904223u;
    return static_cast<float>(seed>>8)/16777216.0f;
}
} // namespace

Result<SignMeshes> MakeRoadSign(SignShape shape,float width,float height,float centreHeight) {
    if ((shape!=SignShape::Octagon && shape!=SignShape::Rectangle)
        || !InRange(width,.15f,3) || !InRange(height,.15f,3)
        || !InRange(centreHeight,height*.5f+.15f,8))
        return MakeError(ErrorCode::InvalidArgument,"Road sign needs a known shape and finite metric dimensions.");
    std::vector<Point2> polygon;
    if (shape==SignShape::Octagon) {
        constexpr float c=.20710678118f;
        for (const auto p:std::array<Point2,8>{{{-c,.5f},{c,.5f},{.5f,c},{.5f,-c},
                {c,-.5f},{-c,-.5f},{-.5f,-c},{-.5f,c}}})
            polygon.push_back({p[0]*width,centreHeight+p[1]*height});
    } else {
        polygon={{-width*.5f,centreHeight+height*.5f},{width*.5f,centreHeight+height*.5f},
            {width*.5f,centreHeight-height*.5f},{-width*.5f,centreHeight-height*.5f}};
    }
    SignMeshes result;
    const Point center{0,centreHeight,-.035f};
    const Point n{0,0,-1};
    for (std::size_t i=0;i<polygon.size();++i) {
        const auto a=polygon[i],b=polygon[(i+1)%polygon.size()];
        const auto start=static_cast<std::uint32_t>(result.face.vertices.size());
        for (const Point p:{center,Point{a[0],a[1],-.035f},Point{b[0],b[1],-.035f}})
            result.face.vertices.emplace_back(p,kWhite,
                Point2{p[0]/width+.5f,.5f-(p[1]-centreHeight)/height},n);
        result.face.indices.insert(result.face.indices.end(),{start,start+1,start+2});
    }
    Prism(result.support,polygon,-.030f,.002f,kSteel);
    Cylinder(result.support,centreHeight+height*.27f,.032f,.070f,kSteel);
    // Brackets close the small gap from the sign plate to the post.
    for (float dy:{-.21f,.21f})
        Box(result.support,{-.055f,centreHeight+height*dy-.022f,.002f},
            {.055f,centreHeight+height*dy+.022f,.074f},kSteel);
    return result;
}

Result<MeshData> MakePicketFence(float length,float height) {
    if (!InRange(length,.45f,64) || !InRange(height,.3f,3))
        return MakeError(ErrorCode::InvalidArgument,"Picket fence needs finite length [.45,64] and height [.3,3] meters.");
    MeshData mesh;
    const float clear=length-.26f;
    const int count=std::max(1,static_cast<int>(clear/.145f));
    const float spacing=clear/static_cast<float>(count);
    const float width=std::min(.083f,spacing*.60f);
    const float slatHeight=height-.09f;
    for (int i=0;i<count;++i) {
        const float center=-clear*.5f+(static_cast<float>(i)+.5f)*spacing;
        const float bevel=std::min(.020f,width*.24f);
        const std::array<Point2,6> outline{{
            {center-width*.5f,slatHeight-.035f},{center-width*.5f+bevel,slatHeight},
            {center+width*.5f-bevel,slatHeight},{center+width*.5f,slatHeight-.035f},
            {center+width*.5f,.035f},{center-width*.5f,.035f}}};
        const float shade=.95f+static_cast<float>((i*7)%5)*.012f;
        Prism(mesh,outline,-.025f,.025f,{kWood[0]*shade,kWood[1]*shade,kWood[2]*shade,1});
    }
    for (float x:{-length*.5f+.065f,length*.5f-.065f}) {
        const std::array<Point2,6> outline{{{x-.065f,height-.025f},{x-.042f,height},
            {x+.042f,height},{x+.065f,height-.025f},{x+.065f,0},{x-.065f,0}}};
        Prism(mesh,outline,-.025f,.065f,kWood);
    }
    for (float y:{height*.30f,height*.69f})
        Box(mesh,{-length*.5f+.10f,y-.035f,.025f},
            {length*.5f-.10f,y+.035f,.065f},kWood);
    return mesh;
}

Result<MeshData> MakeRoadRepairPatch(float width,float depth,std::uint32_t seed) {
    if (!InRange(width,.10f,40) || !InRange(depth,.10f,80))
        return MakeError(ErrorCode::InvalidArgument,"Road repair needs finite width [.1,40] and depth [.1,80] meters.");
    const float x=width*.5f,z=depth*.5f;
    std::array<float,8> cut{};
    for (float& value:cut) value=.11f+.09f*Random(seed);
    const std::array<Point,8> perimeter{{{-x,0,-z+depth*cut[0]},
        {-x,0,z-depth*cut[1]},{-x+width*cut[2],0,z},{x-width*cut[3],0,z},
        {x,0,z-depth*cut[4]},{x,0,-z+depth*cut[5]},
        {x-width*cut[6],0,-z},{-x+width*cut[7],0,-z}}};
    MeshData mesh;
    for (std::size_t i=0;i<perimeter.size();++i)
        Tri(mesh,{0,0,0},perimeter[i],perimeter[(i+1)%perimeter.size()],kWhite);
    return mesh;
}

} // namespace hollow::game::street
