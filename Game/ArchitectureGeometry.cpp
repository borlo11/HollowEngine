#include "Game/ArchitectureGeometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace hollow::game::architecture {
namespace {
using Point=std::array<float,3>;
using Color=std::array<float,4>;
constexpr Color white{.92f,.91f,.84f,1};
constexpr Color wood{.84f,.76f,.63f,1};
constexpr Color stone{.83f,.81f,.73f,1};
constexpr Color steel{.66f,.70f,.69f,1};
constexpr Color dark{.30f,.35f,.34f,1};
constexpr Color glass{.84f,.96f,.95f,1};
constexpr Color roofTint{.80f,.83f,.78f,1};

Point Add(const Point& a,const Point& b) { return {a[0]+b[0],a[1]+b[1],a[2]+b[2]}; }
Point Sub(const Point& a,const Point& b) { return {a[0]-b[0],a[1]-b[1],a[2]-b[2]}; }
Point Mul(const Point& p,float value) { return {p[0]*value,p[1]*value,p[2]*value}; }
Point Cross(const Point& a,const Point& b) {
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
Point Unit(const Point& p) {
    return Mul(p,1/std::sqrt(p[0]*p[0]+p[1]*p[1]+p[2]*p[2]));
}
std::array<float,2> Uv(const Point& p,const Point& n) {
    if (std::abs(n[1])>=std::abs(n[0]) && std::abs(n[1])>=std::abs(n[2])) return {p[0],-p[2]};
    if (std::abs(n[2])>=std::abs(n[0])) return {n[2]<0?p[0]:-p[0],-p[1]};
    return {n[0]<0?-p[2]:p[2],-p[1]};
}
void Quad(MeshData& mesh,const Point& a,const Point& b,const Point& c,const Point& d,const Color& tint) {
    const auto n=Unit(Cross(Sub(b,a),Sub(c,a)));
    const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
    for (const auto& p:{a,b,c,d}) mesh.vertices.emplace_back(p,tint,Uv(p,n),n);
    for (auto index:{0u,1u,2u,0u,2u,3u}) mesh.indices.push_back(base+index);
}
void Tri(MeshData& mesh,const Point& a,const Point& b,const Point& c,const Color& tint) {
    const auto n=Unit(Cross(Sub(b,a),Sub(c,a)));
    const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
    for (const auto& p:{a,b,c}) mesh.vertices.emplace_back(p,tint,Uv(p,n),n);
    mesh.indices.insert(mesh.indices.end(),{base,base+1,base+2});
}
void Box(MeshData& mesh,Point lo,Point hi,const Color& tint) {
    const auto [x0,y0,z0]=lo; const auto [x1,y1,z1]=hi;
    Quad(mesh,{x0,y1,z0},{x1,y1,z0},{x1,y0,z0},{x0,y0,z0},tint);
    Quad(mesh,{x1,y1,z1},{x0,y1,z1},{x0,y0,z1},{x1,y0,z1},tint);
    Quad(mesh,{x0,y1,z1},{x0,y1,z0},{x0,y0,z0},{x0,y0,z1},tint);
    Quad(mesh,{x1,y1,z0},{x1,y1,z1},{x1,y0,z1},{x1,y0,z0},tint);
    Quad(mesh,{x0,y1,z0},{x0,y1,z1},{x1,y1,z1},{x1,y1,z0},tint);
    Quad(mesh,{x0,y0,z1},{x0,y0,z0},{x1,y0,z0},{x1,y0,z1},tint);
}
void Block(MeshData& mesh,Point center,Point size,const Color& tint) {
    Box(mesh,Sub(center,Mul(size,.5f)),Add(center,Mul(size,.5f)),tint);
}

// A closed oriented square-section beam, equally useful for diagonal braces
// and raking fascia. Orthogonal sections keep all faces planar and nonzero.
void Beam(MeshData& mesh,Point from,Point to,float width,float depth,const Color& tint) {
    const Point axis=Unit(Sub(to,from));
    const Point seed=std::abs(axis[1])>.9f?Point{0,0,1}:Point{0,1,0};
    const Point u=Mul(Unit(Cross(axis,seed)),width*.5f);
    const Point v=Mul(Unit(Cross(axis,u)),depth*.5f);
    const std::array<Point,4> a{Add(Add(from,u),v),Add(Sub(from,u),v),Sub(Sub(from,u),v),Add(Sub(from,v),u)};
    const std::array<Point,4> b{Add(Add(to,u),v),Add(Sub(to,u),v),Sub(Sub(to,u),v),Add(Sub(to,v),u)};
    Quad(mesh,a[3],a[2],a[1],a[0],tint);
    Quad(mesh,b[0],b[1],b[2],b[3],tint);
    for (std::size_t i=0;i<4;++i) {
        const auto j=(i+1)%4;
        Quad(mesh,a[i],a[j],b[j],b[i],tint);
    }
}

void Tube(MeshData& mesh,Point from,Point to,float radius,const Color& tint,int sides=10) {
    const Point axis=Unit(Sub(to,from));
    const Point seed=std::abs(axis[1])>.9f?Point{0,0,1}:Point{0,1,0};
    const Point u=Unit(Cross(axis,seed)),v=Unit(Cross(axis,u));
    for (int side=0;side<sides;++side) {
        const float a=static_cast<float>(side)*2*std::numbers::pi_v<float>/static_cast<float>(sides);
        const float b=static_cast<float>(side+1)*2*std::numbers::pi_v<float>/static_cast<float>(sides);
        const auto offset=[&](float angle) { return Mul(Add(Mul(u,std::cos(angle)),Mul(v,std::sin(angle))),radius); };
        const Point p=offset(a),q=offset(b);
        Quad(mesh,Add(from,p),Add(from,q),Add(to,q),Add(to,p),tint);
        Tri(mesh,from,Add(from,q),Add(from,p),tint);
        Tri(mesh,to,Add(to,p),Add(to,q),tint);
    }
}

Point Rotate(Point p,float yaw,Point center) {
    const float sine=std::sin(yaw),cosine=std::cos(yaw);
    return {center[0]+cosine*p[0]+sine*p[2],center[1]+p[1],center[2]-sine*p[0]+cosine*p[2]};
}
void Gable(MeshData& mesh,Point center,float width,float depth,float rise,const Color& tint,float yaw=0) {
    const float x=width*.5f,z=depth*.5f;
    const auto p=[&](float px,float py,float pz) { return Rotate({px,py,pz},yaw,center); };
    Quad(mesh,p(-x,0,-z),p(-x,0,z),p(0,rise,z),p(0,rise,-z),tint);
    Quad(mesh,p(0,rise,-z),p(0,rise,z),p(x,0,z),p(x,0,-z),tint);
    Tri(mesh,p(-x,0,-z),p(0,rise,-z),p(x,0,-z),tint);
    Tri(mesh,p(x,0,z),p(0,rise,z),p(-x,0,z),tint);
    Quad(mesh,p(-x,0,z),p(-x,0,-z),p(x,0,-z),p(x,0,z),tint);
}
void Pyramid(MeshData& mesh,Point center,float width,float depth,float rise,const Color& tint) {
    const float x=width*.5f,z=depth*.5f;
    const Point top{center[0],center[1]+rise,center[2]};
    const Point a=Add(center,{-x,0,-z}),b=Add(center,{x,0,-z}),c=Add(center,{x,0,z}),d=Add(center,{-x,0,z});
    Tri(mesh,a,top,b,tint); Tri(mesh,b,top,c,tint); Tri(mesh,c,top,d,tint); Tri(mesh,d,top,a,tint);
    Quad(mesh,a,b,c,d,tint);
}

bool Residential(Profile profile) {
    return profile==Profile::PorchHouse || profile==Profile::RanchHouse || profile==Profile::CraftsmanHouse;
}

// Opening coordinates are tangent to a facade; normalAxis is X or Z. Frames
// sit outside the aperture, and panes are recessed, rather than dark decals.
void Window(Details& result,int normalAxis,float sign,float plane,float a0,float a1,float y0,float y1,
        bool shutters,unsigned variation) {
    const int tangent=normalAxis==2?0:2;
    const auto piece=[&](MeshData& target,float loA,float hiA,float loY,float hiY,float loDepth,float hiDepth,const Color& tint) {
        Point low{},high{};
        low[tangent]=loA; high[tangent]=hiA;
        low[1]=loY; high[1]=hiY;
        low[normalAxis]=std::min(plane+sign*loDepth,plane+sign*hiDepth);
        high[normalAxis]=std::max(plane+sign*loDepth,plane+sign*hiDepth);
        Box(target,low,high,tint);
    };
    constexpr float frame=.055f;
    for (float edge:{a0,a1}) piece(result.trim,edge-frame,edge+frame,y0-.04f,y1+.04f,-.015f,.060f,white);
    piece(result.trim,a0-frame,a1+frame,y0-.055f,y0+.025f,-.02f,.13f,white);
    piece(result.trim,a0-frame,a1+frame,y1-.01f,y1+.065f,-.02f,.075f,white);
    piece(result.glazing,a0+.007f,a1-.007f,y0+.015f,y1-.015f,-.075f,-.069f,glass);
    const int divisions=a1-a0>1.8f?3:2;
    for (int n=1;n<divisions;++n) {
        const float center=a0+(a1-a0)*static_cast<float>(n)/static_cast<float>(divisions);
        piece(result.trim,center-.017f,center+.017f,y0,y1,-.015f,.04f,white);
    }
    const float railY=y0+(y1-y0)*(variation%2==0?.58f:.70f);
    piece(result.trim,a0,a1,railY-.018f,railY+.018f,-.015f,.04f,white);
    if (shutters) {
        const Color tint=variation%2==0?Color{.36f,.44f,.38f,1}:Color{.50f,.39f,.30f,1};
        for (float side:{-1.0f,1.0f}) {
            const float center=side<0?a0-.19f:a1+.19f;
            piece(result.timber,center-.102f,center+.102f,y0-.02f,y1+.02f,.025f,.06f,tint);
            for (float y=y0+.04f;y<y1-.03f;y+=.095f)
                piece(result.trim,center-.09f,center+.09f,y,y+.018f,.061f,.075f,tint);
            for (float y:{y0+.15f,y1-.15f})
                piece(result.metal,center-.08f,center+.08f,y,y+.022f,.076f,.086f,dark);
        }
    }
}

void FoundationAndDoor(Details& result,Point size,bool residential) {
    const auto [w,h,d]=size;
    const float left=(residential?-.30f:-.085f)*w,right=(residential?-.10f:.085f)*w;
    const float doorTop=(residential?.70f:.72f)*h,front=-d*.5f;
    Box(result.masonry,{-w*.5f-.03f,-.035f,front-.04f},{left-.025f,.19f,front+.07f},stone);
    Box(result.masonry,{right+.025f,-.035f,front-.04f},{w*.5f+.03f,.19f,front+.07f},stone);
    for (float side:{-1.0f,1.0f}) {
        Block(result.masonry,{side*(w*.5f+.015f),.08f,0},{.09f,.23f,d},stone);
        Block(result.trim,{side*(w*.5f+.02f),h*.5f,front+.04f},{.105f,h,.12f},white);
        Block(result.trim,{side*(w*.5f+.02f),h*.5f,d*.5f-.04f},{.105f,h,.12f},white);
    }
    Block(result.masonry,{0,.08f,d*.5f+.015f},{w,.23f,.09f},stone);
    Box(result.trim,{left-.065f,.025f,front-.075f},{left-.006f,doorTop+.055f,front+.04f},white);
    Box(result.trim,{right+.006f,.025f,front-.075f},{right+.065f,doorTop+.055f,front+.04f},white);
    Box(result.trim,{left-.065f,doorTop,front-.075f},{right+.065f,doorTop+.07f,front+.04f},white);
    if (!residential) {
        // Human-scale entrance with a glazed transom in the oversized shell.
        constexpr float headroom=2.18f;
        Box(result.trim,{left,headroom,front-.045f},{right,headroom+.045f,front+.035f},white);
        if (doorTop>headroom+.085f)
            Box(result.glazing,{left+.04f,headroom+.046f,front+.035f},{right-.04f,doorTop-.015f,front+.042f},glass);
        Block(result.metal,{right+.16f,1.65f,front-.07f},{.095f,.14f,.055f},dark);
    }
}

void RoofEdgesAndServices(Details& result,Point size,Profile profile,unsigned variation) {
    const auto [w,h,d]=size;
    const float ex=(w+.65f)*.5f,ez=(d+.65f)*.5f;
    const bool residential=Residential(profile);
    const float rise=RoofRise({w,h,d},profile);
    for (float z:{-ez,ez}) {
        Beam(result.trim,{-ex,h-.015f,z},{0,h+rise,z},.085f,.105f,white);
        Beam(result.trim,{0,h+rise,z},{ex,h-.015f,z},.085f,.105f,white);
    }
    for (float side:{-1.0f,1.0f}) {
        Block(result.trim,{side*ex,h-.06f,0},{.085f,.17f,2*ez},white);
        Tube(result.metal,{side*ex,h-.035f,-ez},{side*ex,h-.035f,ez},.052f,steel);
        const float z=side<0?d*.41f:-d*.41f;
        const float x=side*(w*.5f+.085f);
        Tube(result.metal,{x,.20f,z},{x,h-.05f,z},.028f,steel,8);
        Tube(result.metal,{x,h-.05f,z},{side*ex,h-.05f,z},.028f,steel,8);
        Tube(result.metal,{x,.20f,z},{x+side*.20f,.10f,z},.029f,steel,8);
    }
    Tube(result.metal,{0,h+rise+.018f,-ez},{0,h+rise+.018f,ez},.037f,steel,8);
    if (residential && variation%3!=1) {
        const float x=(variation%2==0?1.0f:-1.0f)*w*.27f;
        const float z=(static_cast<float>(variation%3)-1)*d*.18f;
        const float base=h+rise*(1-2*std::abs(x)/(w+.65f))-.10f;
        Block(result.masonry,{x,base+.55f,z},{.53f,1.1f,.64f},stone);
        Block(result.trim,{x,base+1.12f,z},{.70f,.10f,.80f},white);
        Tube(result.metal,{x,base+1.17f,z},{x,base+1.34f,z},.12f,dark,10);
    } else {
        const float x=w*.28f,z=d*.22f;
        const float base=h+rise*(1-2*x/(w+.65f));
        Tube(result.metal,{x,base-.04f,z},{x,base+.54f,z},.065f,steel);
        Block(result.metal,{x,base+.54f,z},{.25f,.035f,.25f},dark);
    }
    // Meter and conduit are placed on a rear side wall, away from doors/windows.
    const float sign=variation%2==0?1.0f:-1.0f,x=sign*(w*.5f+.10f),z=d*.33f;
    Block(result.metal,{x,1.05f,z},{.18f,.38f,.28f},steel);
    Tube(result.metal,{x-sign*.02f,.12f,z},{x-sign*.02f,2.1f,z},.018f,steel,8);
    Tube(result.glazing,{x+sign*.09f,1.12f,z},{x+sign*.13f,1.12f,z},.095f,glass,12);
}

void LeanRoof(Details& result,float x0,float x1,float front,float back,float frontY,float backY) {
    constexpr float thickness=.055f;
    Quad(result.roof,{x0,frontY,front},{x0,backY,back},{x1,backY,back},{x1,frontY,front},roofTint);
    Quad(result.roof,{x1,frontY-thickness,front},{x1,backY-thickness,back},
        {x0,backY-thickness,back},{x0,frontY-thickness,front},roofTint);
    Quad(result.roof,{x0,frontY,front},{x1,frontY,front},{x1,frontY-thickness,front},{x0,frontY-thickness,front},roofTint);
    Quad(result.roof,{x1,backY,back},{x0,backY,back},{x0,backY-thickness,back},{x1,backY-thickness,back},roofTint);
    Quad(result.roof,{x0,backY,back},{x0,frontY,front},{x0,frontY-thickness,front},{x0,backY-thickness,back},roofTint);
    Quad(result.roof,{x1,frontY,front},{x1,backY,back},{x1,backY-thickness,back},{x1,frontY-thickness,front},roofTint);
}

void HousePorch(Details& result,Point size,Profile profile,unsigned variation) {
    const auto [w,h,d]=size;
    const float door=-.2f*w;
    const bool ranch=profile==Profile::RanchHouse,craftsman=profile==Profile::CraftsmanHouse;
    const auto span=HousePorchSpan({w,h,d},profile);
    const float x0=span.minX,x1=span.maxX,width=x1-x0,center=(x0+x1)*.5f;
    const float back=-d*.5f+.015f,front=-d*.5f-1.55f;
    for (float z=front+.055f;z<back-.03f;z+=.12f) {
        const float tone=static_cast<int>((z-front)*20)%3==0?.88f:1.0f;
        Block(result.timber,{center,-.006f,z},{width,.056f,.112f},{wood[0]*tone,wood[1]*tone,wood[2]*tone,1});
    }
    constexpr float beamY=2.62f;
    for (float x:{x0+.12f,x1-.12f}) {
        for (float z:{front+.13f,back-.07f}) {
            Block(result.trim,{x,(beamY+.035f)*.5f,z},{craftsman?.16f:.115f,beamY-.035f,.115f},white);
            if (craftsman) Block(result.masonry,{x,.22f,z},{.34f,.44f,.32f},stone);
        }
        Beam(result.timber,{x,2.04f,front+.13f},{x+(x<center?.54f:-.54f),beamY-.03f,front+.13f},.07f,.07f,wood);
        for (float y:{.45f,.82f}) Block(result.trim,{x,y,(front+back)*.5f},{.065f,.065f,back-front},white);
    }
    Block(result.trim,{center,beamY,front+.13f},{width,.16f,.15f},white);
    const float openLeft=door-.75f,openRight=door+.75f;
    for (float y:{.45f,.82f}) {
        if (openLeft>x0+.08f) Block(result.trim,{(x0+openLeft)*.5f,y,front+.13f},{openLeft-x0,.065f,.07f},white);
        if (openRight<x1-.08f) Block(result.trim,{(openRight+x1)*.5f,y,front+.13f},{x1-openRight,.065f,.07f},white);
    }
    // Narrow vertical balusters stop before the 1.5m entrance passage.
    for (float x=x0+.29f;x<x1-.15f;x+=.23f)
        if (x<openLeft-.04f || x>openRight+.04f) Block(result.trim,{x,.64f,front+.13f},{.025f,.34f,.025f},white);
    if (ranch) LeanRoof(result,x0-.13f,x1+.13f,front-.08f,back+.05f,2.71f,2.94f);
    else {
        Gable(result.roof,{center,2.73f,(front+back)*.5f},width+.28f,back-front+.18f,craftsman?.64f:.47f,roofTint);
        Beam(result.trim,{x0-.14f,2.73f,front-.09f},{center,craftsman?3.37f:3.20f,front-.09f},.085f,.075f,white);
        Beam(result.trim,{center,craftsman?3.37f:3.20f,front-.09f},{x1+.14f,2.73f,front-.09f},.085f,.075f,white);
        if (craftsman) {
            Beam(result.timber,{center,2.77f,front-.10f},{center,3.29f,front-.10f},.075f,.07f,wood);
            Beam(result.timber,{center-.75f,2.78f,front-.10f},{center,3.22f,front-.10f},.06f,.06f,wood);
            Beam(result.timber,{center+.75f,2.78f,front-.10f},{center,3.22f,front-.10f},.06f,.06f,wood);
        }
    }
    // Compact wall lantern mounted beside, rather than within, the doorway.
    Block(result.metal,{-.30f*w-.16f,1.77f,-d*.5f-.09f},{.12f,.26f,.13f},dark);
    Block(result.glazing,{-.30f*w-.16f,1.77f,-d*.5f-.16f},{.082f,.16f,.035f},{1,.89f,.63f,1});
    // Roof dormers alter the house silhouette without modifying its shell.
    if (craftsman || (profile==Profile::PorchHouse && variation%2==0)) {
        const float x=w*.25f,z=(variation%2==0?-.13f:.14f)*d;
        const float base=h+RoofRise({w,h,d},profile)*(1-2*(x+.5f)/(w+.65f))-.08f;
        // The attic window has a real opening too; a solid dormer box would
        // hide the recessed pane behind its front face.
        Box(result.timber,{x-.675f,base,z-.625f},{x-.59f,base+.84f,z+.625f},wood);
        for (float edge:{z-.625f,z+.54f})
            Box(result.timber,{x-.59f,base,edge},{x+.675f,base+.84f,edge+.085f},wood);
        Box(result.timber,{x+.59f,base,z-.54f},{x+.675f,base+.22f,z+.54f},wood);
        Box(result.timber,{x+.59f,base+.70f,z-.54f},{x+.675f,base+.84f,z+.54f},wood);
        for (float edge:{z-.54f,z+.37f})
            Box(result.timber,{x+.59f,base+.22f,edge},{x+.675f,base+.70f,edge+.17f},wood);
        Gable(result.roof,{x,base+.84f,z},1.50f,1.55f,.42f,roofTint,-std::numbers::pi_v<float>*.5f);
        Window(result,0,1,x+.675f,z-.37f,z+.37f,base+.22f,base+.70f,false,variation);
    }
}

void CommercialFront(Details& result,Point size,Profile profile,unsigned variation) {
    const auto [w,h,d]=size;
    const float front=-d*.5f;
    const bool generalStore=profile==Profile::Retail && variation==1000u;
    const bool postOffice=profile==Profile::Retail && variation==1002u;
    for (float side:{-1.0f,1.0f}) {
        const float x=side*.28f*w;
        if (profile==Profile::Garage) {
            // Closed overhead doors sit over the old window bays. The central
            // service entrance remains the unchanged, usable physical opening.
            const float yTop=h*.70f;
            Box(result.metal,{x-.15f*w,.025f,front-.040f},{x+.15f*w,yTop,front-.004f},{.79f,.81f,.76f,1});
            for (float y=.11f;y<yTop-.02f;y+=.15f)
                Block(result.metal,{x,y,front-.053f},{.30f*w,.022f,.026f},steel);
            for (float edge:{x-.15f*w,x+.15f*w}) Block(result.trim,{edge,yTop*.5f,front-.065f},{.09f,yTop,.07f},white);
            Block(result.trim,{x,yTop+.055f,front-.065f},{.30f*w+.12f,.11f,.07f},white);
            Block(result.metal,{x,.93f,front-.080f},{.22f,.055f,.045f},dark);
            if (variation%2==0) {
                for (float pane:{-.075f,.075f})
                    Block(result.glazing,{x+pane*w,1.95f,front-.065f},{.105f*w,.25f,.02f},glass);
            }
        } else {
            // General Store: broad display bays below a continuous timber
            // awning. Post Office: smaller, evenly spaced service windows
            // and a masonry plinth. Both retain the central usable doorway.
            const float bay=generalStore?.18f:postOffice?.11f:.15f;
            Window(result,2,-1,front,x-bay*w,x+bay*w,
                generalStore?h*.18f:postOffice?h*.30f:h*.22f,
                generalStore?h*.67f:postOffice?h*.62f:h*.70f,
                postOffice,variation);
        }
    }
    if (generalStore) {
        // The canopy is a pedestrian-scale overhead element.  Keep its soffit
        // above the shared 2.15 m access corridor used by TownPlan::EntrancePath
        // and the authored-geometry regression test.
        const float awningY=2.35f;
        LeanRoof(result,-w*.47f,w*.47f,front-.92f,front-.05f,awningY,awningY+.18f);
        Block(result.trim,{0,awningY,front-.94f},{w*.98f,.12f,.13f},wood);
        // The canopy is continuous overhead, but its posts must frame the
        // same central doorway used by FoundationAndDoor/TownPlan.
        const float doorHalf=.085f*w;
        for (float x=-w*.42f;x<=w*.42f;x+=w*.21f)
            if (std::abs(x)>doorHalf+.055f)
                Block(result.timber,{x,.18f,front-.88f},{.055f,.36f,.055f},wood);
    } else if (postOffice) {
        // Keep the authored plinth, but preserve the real central entrance
        // opening.  A single full-width block here used to bridge the door
        // and physically occupy the TownPlan entrance strip.
        const float doorHalf=.085f*w;
        const float outer=w*.5f+.04f;
        const float leftWidth=outer-doorHalf,rightWidth=outer-doorHalf;
        Block(result.masonry,{-(outer+doorHalf)*.5f,.13f,front-.055f},
            {leftWidth,.26f,.16f},stone);
        Block(result.masonry,{(outer+doorHalf)*.5f,.13f,front-.055f},
            {rightWidth,.26f,.16f},stone);
        Block(result.trim,{0,h*.78f,front-.10f},{w*.76f,.10f,.16f},white);
        for (float x=-w*.34f;x<=w*.34f;x+=w*.17f)
            Block(result.trim,{x,h*.72f,front-.11f},{.045f,.42f,.08f},white);
    }
    // Cornice with a shadow line and small, regularly spaced masonry dentils.
    Block(result.trim,{0,h*.94f,front-.075f},{w+.10f,.13f,.19f},white);
    Block(result.masonry,{0,h*.91f,front-.035f},{w,.065f,.09f},stone);
    for (float x=-w*.5f+.16f;x<w*.5f-.10f;x+=.33f)
        Block(result.trim,{x,h*.922f,front-.10f},{.115f,.085f,.13f},white);
    if (profile==Profile::Diner) {
        for (float side:{-1.0f,1.0f}) {
            const float x0=side<0?-w*.5f:.085f*w+.04f;
            const float x1=side<0?-.085f*w-.04f:w*.5f;
            for (float y:{.28f,.39f,.50f,.61f})
                Block(result.metal,{(x0+x1)*.5f,y,front-.065f},{x1-x0,.035f,.055f},steel);
        }
        Block(result.metal,{0,h*.76f,front-.065f},{w,.065f,.065f},steel);
    }
    if (profile==Profile::Garage || profile==Profile::Diner || variation%2==0) {
        const float x=w*.24f,z=d*.20f;
        const float base=h+RoofRise({w,h,d},profile)*(1-2*x/(w+.65f))+.04f;
        Block(result.metal,{x,base+.23f,z},{.90f,.46f,.80f},steel);
        for (float y=base+.08f;y<base+.43f;y+=.065f)
            Block(result.metal,{x,y,z-.405f},{.75f,.022f,.035f},dark);
        Tube(result.metal,{x,base+.47f,z},{x,base+.505f,z},.28f,dark,16);
    }
}

void CivicPortico(Details& result,Point size,bool hall) {
    const auto [w,h,d]=size;
    const float width=hall?7.4f:6.1f,front=-d*.5f-1.58f,back=-d*.5f+.015f;
    Block(result.masonry,{0,-.009f,(front+back)*.5f},{width,.062f,back-front},stone);
    for (float x:{-width*.5f+.25f,width*.5f-.25f}) {
        for (float z:{front+.18f,back-.11f}) {
            Block(result.masonry,{x,.11f,z},{.42f,.22f,.42f},stone);
            Tube(result.trim,{x,.22f,z},{x,3.22f,z},.12f,white,12);
            for (float y:{.27f,3.16f}) Block(result.trim,{x,y,z},{.30f,.12f,.30f},white);
        }
    }
    Block(result.trim,{0,3.26f,front+.18f},{width,.20f,.25f},white);
    Gable(result.roof,{0,3.40f,(front+back)*.5f},width+.25f,back-front+.20f,hall?.90f:.78f,roofTint);
    Beam(result.trim,{-width*.5f-.125f,3.40f,front-.105f},{0,hall?4.30f:4.18f,front-.105f},.12f,.11f,white);
    Beam(result.trim,{0,hall?4.30f:4.18f,front-.105f},{width*.5f+.125f,3.40f,front-.105f},.12f,.11f,white);
    // Clock/louver cupolas distinguish the two civic silhouettes.
    const float base=h+RoofRise({w,h,d},hall?Profile::CommunityHall:Profile::Municipal)-.08f;
    const float half=hall?.76f:.61f,bodyHeight=hall?1.32f:1.12f;
    // Keep the platform top/body unchanged, but sink the lower flashing into
    // both roof pitches so the outside edges never float above the shingles.
    Block(result.trim,{0,base+.01f,0},{half*2+.23f,.26f,half*2+.23f},white);
    if (hall) {
        Block(result.timber,{0,base+.14f+bodyHeight*.5f,0},{half*2,bodyHeight,half*2},wood);
        const float cy=base+.14f+bodyHeight*.57f,cz=-half-.025f;
        Tube(result.trim,{0,cy,cz+.008f},{0,cy,cz-.035f},.42f,white,32);
        Tube(result.metal,{0,cy,cz-.039f},{0,cy,cz-.045f},.37f,dark,32);
        for (int hour=0;hour<12;++hour) {
            const float angle=static_cast<float>(hour)*std::numbers::pi_v<float>/6;
            const Point a{std::sin(angle)*.29f,cy+std::cos(angle)*.29f,cz-.052f};
            const Point b{std::sin(angle)*.34f,cy+std::cos(angle)*.34f,cz-.052f};
            Beam(result.trim,a,b,.018f,.012f,white);
        }
        Beam(result.trim,{0,cy,cz-.058f},{.21f,cy+.12f,cz-.058f},.023f,.015f,white);
        Beam(result.trim,{0,cy,cz-.061f},{-.085f,cy+.26f,cz-.061f},.015f,.015f,white);
    } else {
        for (float x:{-half+.06f,half-.06f})
            for (float z:{-half+.06f,half-.06f})
                Block(result.trim,{x,base+.14f+bodyHeight*.5f,z},{.095f,bodyHeight,.095f},white);
        for (float y=base+.27f;y<base+bodyHeight+.08f;y+=.13f) {
            for (float side:{-1.0f,1.0f}) {
                Block(result.timber,{0,y,side*half},{half*2-.10f,.065f,.075f},wood);
                Block(result.timber,{side*half,y,0},{.075f,.065f,half*2-.10f},wood);
            }
        }
    }
    Block(result.trim,{0,base+bodyHeight+.18f,0},{half*2+.21f,.13f,half*2+.21f},white);
    Pyramid(result.roof,{0,base+bodyHeight+.245f,0},half*2+.34f,half*2+.34f,hall?.62f:.48f,roofTint);
    Tube(result.metal,{0,base+bodyHeight+(hall?.86f:.72f),0},
        {0,base+bodyHeight+(hall?.94f:.90f),0},.028f,steel,8);
}
} // namespace

PorchSpan HousePorchSpan(DirectX::XMFLOAT3 size,Profile profile) noexcept {
    if (!Residential(profile)) return {0,0,0};
    const float width=profile==Profile::RanchHouse?std::min(7.0f,size.x*.80f):
        profile==Profile::CraftsmanHouse?5.2f:3.9f;
    const float center=profile==Profile::RanchHouse?-.10f*size.x:-.20f*size.x;
    return {center-width*.5f,center+width*.5f,-size.z*.5f-1.55f};
}

float RoofRise(DirectX::XMFLOAT3 size,Profile profile) noexcept {
    switch (profile) {
    case Profile::PorchHouse: return .45f*size.x*.26f;
    case Profile::RanchHouse: return .45f*size.x*.21f;
    case Profile::CraftsmanHouse: return .45f*size.x*.34f;
    case Profile::Garage: return .45f*size.x*.14f;
    case Profile::Municipal:
    case Profile::CommunityHall: return .45f*size.x*.20f;
    case Profile::Retail:
    case Profile::Diner: return .45f*size.x*.10f;
    }
    return 0;
}

Result<Details> MakeDetails(DirectX::XMFLOAT3 buildingSize,Profile profile,unsigned variation) {
    const Point size{buildingSize.x,buildingSize.y,buildingSize.z};
    for (float value:size) {
        if (!std::isfinite(value)) return MakeError(ErrorCode::InvalidArgument,"Architecture dimensions must be finite.");
    }
    if (size[0]<8 || size[1]<3.1f || size[2]<6 || size[0]>40 || size[1]>15 || size[2]>40)
        return MakeError(ErrorCode::OutOfRange,"Architecture kit supports widths 8..40m, heights 3.1..15m and depths 6..40m.");
    if (profile<Profile::PorchHouse || profile>Profile::CommunityHall)
        return MakeError(ErrorCode::InvalidArgument,"Unknown architecture profile.");
    Details result;
    const bool residential=Residential(profile);
    FoundationAndDoor(result,size,residential);
    RoofEdgesAndServices(result,size,profile,variation);
    if (residential) {
        Window(result,2,-1,-size[2]*.5f,size[0]*.12f,size[0]*.38f,size[1]*.42f,size[1]*.72f,
            profile!=Profile::RanchHouse,variation);
        for (float side:{-1.0f,1.0f})
            Window(result,0,side,side*size[0]*.5f,-size[2]*.10f,size[2]*.18f,size[1]*.42f,size[1]*.72f,
                profile==Profile::CraftsmanHouse,variation);
        HousePorch(result,size,profile,variation);
    } else {
        CommercialFront(result,size,profile,variation);
        if (profile==Profile::Municipal || profile==Profile::CommunityHall)
            CivicPortico(result,size,profile==Profile::CommunityHall);
    }
    return result;
}
} // namespace hollow::game::architecture
