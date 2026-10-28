#include "Game/StreetGeometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace hollow::game::street {
namespace {
using Point=std::array<float,3>;
using Color=std::array<float,4>;
Point Sub(const Point& a,const Point& b) { return {a[0]-b[0],a[1]-b[1],a[2]-b[2]}; }
Point Cross(const Point& a,const Point& b) {
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
Point Unit(Point p) {
    const float inverse=1/std::sqrt(p[0]*p[0]+p[1]*p[1]+p[2]*p[2]);
    for (float& value:p) value*=inverse;
    // Axis-aligned faces must keep exact normals: UV projection and metric tiling tests use
    // equality, and rounding a flat top to 0.99999994 makes its UVs ambiguous.
    const float ax=std::abs(p[0]),ay=std::abs(p[1]),az=std::abs(p[2]);
    if (ax<1e-6f && az<1e-6f) return {0,p[1]<0?-1.0f:1.0f,0};
    if (ay<1e-6f && az<1e-6f) return {p[0]<0?-1.0f:1.0f,0,0};
    if (ax<1e-6f && ay<1e-6f) return {0,0,p[2]<0?-1.0f:1.0f};
    return p;
}
std::array<float,2> Uv(const Point& p,const Point& n) {
    if (std::abs(n[1])>=std::abs(n[0]) && std::abs(n[1])>=std::abs(n[2])) return {p[0],-p[2]};
    if (std::abs(n[2])>=std::abs(n[0])) return {n[2]<0?p[0]:-p[0],-p[1]};
    return {n[0]<0?-p[2]:p[2],-p[1]};
}
void Tri(MeshData& mesh,Point a,Point b,Point c,Color color) {
    const auto n=Unit(Cross(Sub(b,a),Sub(c,a)));
    const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
    for (const auto& p:{a,b,c}) mesh.vertices.emplace_back(p,color,Uv(p,n),n);
    mesh.indices.insert(mesh.indices.end(),{base,base+1,base+2});
}
void Quad(MeshData& mesh,Point a,Point b,Point c,Point d,Color color) {
    const auto n=Unit(Cross(Sub(b,a),Sub(c,a)));
    const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
    for (const auto& p:{a,b,c,d}) mesh.vertices.emplace_back(p,color,Uv(p,n),n);
    for (auto index:{0u,1u,2u,0u,2u,3u}) mesh.indices.push_back(base+index);
}
void Box(MeshData& mesh,Point lo,Point hi,Color tint) {
    const auto [x0,y0,z0]=lo; const auto [x1,y1,z1]=hi;
    Quad(mesh,{x0,y1,z0},{x1,y1,z0},{x1,y0,z0},{x0,y0,z0},tint);
    Quad(mesh,{x1,y1,z1},{x0,y1,z1},{x0,y0,z1},{x1,y0,z1},tint);
    Quad(mesh,{x0,y1,z1},{x0,y1,z0},{x0,y0,z0},{x0,y0,z1},tint);
    Quad(mesh,{x1,y1,z0},{x1,y1,z1},{x1,y0,z1},{x1,y0,z0},tint);
    Quad(mesh,{x0,y1,z0},{x0,y1,z1},{x1,y1,z1},{x1,y1,z0},tint);
    Quad(mesh,{x0,y0,z1},{x0,y0,z0},{x1,y0,z0},{x1,y0,z1},tint);
}
bool InRange(float value,float low,float high) { return std::isfinite(value) && value>=low && value<=high; }
} // namespace

Result<MeshData> MakeUtilitySpan(float length,float height,float sag) {
    if (!InRange(length,.25f,500) || !InRange(height,.5f,40) || !InRange(sag,0,length*.25f) || sag>height-.20f)
        return MakeError(ErrorCode::InvalidArgument,"Utility span needs length .25..500m, height .5..40m and a nonnegative sag below length/4 and height-.20m.");
    MeshData mesh;
    constexpr unsigned sections=12,sides=6;
    constexpr float radius=.012f;
    constexpr Color color{.23f,.26f,.25f,1};
    mesh.vertices.reserve(3*((sections+1)*(sides+1)+2*(sides+1)));
    mesh.indices.reserve(3*(sections*sides*6+sides*6));
    for (float x:{-.55f,0.0f,.55f}) {
        const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
        float distance=0;
        Point previous{x,height,0};
        for (unsigned section=0;section<=sections;++section) {
            const float t=static_cast<float>(section)/static_cast<float>(sections);
            const Point center{x,height-sag*4*t*(1-t),length*t};
            const Point tangent=Unit({0,-4*sag*(1-2*t)/length,1});
            const Point v{0,tangent[2],-tangent[1]};
            if (section>0) {
                const auto delta=Sub(center,previous);
                distance+=std::sqrt(delta[0]*delta[0]+delta[1]*delta[1]+delta[2]*delta[2]);
            }
            previous=center;
            for (unsigned side=0;side<=sides;++side) {
                const float angle=static_cast<float>(side)*2*std::numbers::pi_v<float>/static_cast<float>(sides);
                const float cosine=std::cos(angle),sine=std::sin(angle);
                const Point normal{cosine,v[1]*sine,v[2]*sine};
                const Point p{center[0]+radius*normal[0],center[1]+radius*normal[1],center[2]+radius*normal[2]};
                mesh.vertices.emplace_back(p,color,std::array<float,2>{angle*radius,distance},normal);
            }
            if (section>0) {
                const auto a=first+(section-1)*(sides+1),b=first+section*(sides+1);
                for (unsigned side=0;side<sides;++side)
                    mesh.indices.insert(mesh.indices.end(),{a+side,a+side+1,b+side+1,a+side,b+side+1,b+side});
            }
        }
        for (unsigned end:{0u,sections}) {
            const float t=static_cast<float>(end)/static_cast<float>(sections);
            const Point center{x,height,length*t};
            const Point tangent=Unit({0,-4*sag*(1-2*t)/length,1});
            const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
            Point normal=tangent;
            if (end==0) for (float& component:normal) component=-component;
            mesh.vertices.emplace_back(center,color,std::array<float,2>{0,0},normal);
            for (unsigned side=0;side<sides;++side) {
                const auto& source=mesh.vertices[first+end*(sides+1)+side];
                const auto offset=Sub(source.position,center);
                mesh.vertices.emplace_back(source.position,color,std::array<float,2>{offset[0],offset[1]},normal);
            }
            for (unsigned side=0;side<sides;++side) {
                const auto a=base+1+side,b=base+1+(side+1)%sides;
                if (end==0) mesh.indices.insert(mesh.indices.end(),{base,b,a});
                else mesh.indices.insert(mesh.indices.end(),{base,a,b});
            }
        }
    }
    return mesh;
}

Result<MeshData> MakeKerb(float length) {
    if (!InRange(length,.10f,500)) return MakeError(ErrorCode::InvalidArgument,"Kerb length must be finite and between .10 and 500 meters.");
    MeshData mesh;
    constexpr std::array<std::array<float,2>,6> section{{{-.08f,0},{.08f,0},{.08f,.065f},
        {.055f,.09f},{-.055f,.09f},{-.08f,.065f}}};
    constexpr Color tint{.85f,.86f,.82f,1};
    for (std::size_t side=0;side<section.size();++side) {
        const auto& a=section[side]; const auto& b=section[(side+1)%section.size()];
        Quad(mesh,{a[0],a[1],0},{b[0],b[1],0},{b[0],b[1],length},{a[0],a[1],length},tint);
        Tri(mesh,{0,.04f,0},{b[0],b[1],0},{a[0],a[1],0},tint);
        Tri(mesh,{0,.04f,length},{a[0],a[1],length},{b[0],b[1],length},tint);
    }
    return mesh;
}

Result<RaisedBed> MakeRaisedBed(float width,float depth,float height) {
    if (!InRange(width,.30f,20) || !InRange(depth,.30f,20) || !InRange(height,.12f,1.2f))
        return MakeError(ErrorCode::InvalidArgument,"Raised bed needs finite widths/depths .30..20m and height .12..1.2m.");
    RaisedBed result;
    const float x=width*.5f,z=depth*.5f;
    constexpr float thickness=.055f;
    constexpr Color timber{.78f,.70f,.56f,1};
    for (float px:{-x+.0325f,x-.0325f})
        for (float pz:{-z+.0325f,z-.0325f})
            Box(result.border,{px-.0325f,0,pz-.0325f},{px+.0325f,height,pz+.0325f},timber);
    unsigned course=0;
    for (float y=0;y<height-.0001f;y+=.15f,++course) {
        const float top=std::min(y+.147f,height);
        const float shade=course%2==0?1.0f:.90f;
        const Color tint{timber[0]*shade,timber[1]*shade,timber[2]*shade,1};
        for (float side:{-1.0f,1.0f}) {
            const float nearZ=side<0?-z:z-thickness;
            const float nearX=side<0?-x:x-thickness;
            Box(result.border,{-x+.065f,y,nearZ},{x-.065f,top,nearZ+thickness},tint);
            Box(result.border,{nearX,y,-z+.065f},{nearX+thickness,top,z-.065f},tint);
        }
    }
    constexpr unsigned grid=4;
    std::array<std::array<Point,grid+1>,grid+1> top{};
    for (unsigned row=0;row<=grid;++row) {
        for (unsigned column=0;column<=grid;++column) {
            const float px=-x+.07f+(width-.14f)*static_cast<float>(column)/static_cast<float>(grid);
            const float pz=-z+.07f+(depth-.14f)*static_cast<float>(row)/static_cast<float>(grid);
            const float roughness=static_cast<float>((column*7+row*11)%5)*.0015f;
            top[row][column]={px,height-.06f-roughness,pz};
        }
    }
    constexpr Color soil{.30f,.23f,.16f,1};
    for (unsigned row=0;row<grid;++row) {
        for (unsigned column=0;column<grid;++column) {
            Tri(result.soil,top[row][column],top[row+1][column],top[row+1][column+1],soil);
            Tri(result.soil,top[row][column],top[row+1][column+1],top[row][column+1],soil);
        }
    }
    const auto edge=[&](Point a,Point b) { Quad(result.soil,a,b,{b[0],.015f,b[2]},{a[0],.015f,a[2]},soil); };
    for (unsigned i=0;i<grid;++i) {
        edge(top[0][i],top[0][i+1]); edge(top[i][grid],top[i+1][grid]);
        edge(top[grid][i+1],top[grid][i]); edge(top[i+1][0],top[i][0]);
    }
    Quad(result.soil,{-x+.07f,.015f,z-.07f},{-x+.07f,.015f,-z+.07f},
        {x-.07f,.015f,-z+.07f},{x-.07f,.015f,z-.07f},soil);
    return result;
}
} // namespace hollow::game::street
