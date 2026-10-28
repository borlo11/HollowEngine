#include "Game/NeighborhoodGeometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace hollow::game::neighborhood {
namespace {
using Point = std::array<float,3>;
using Tint = std::array<float,4>;
constexpr Tint wood{.86f,.83f,.76f,1};
constexpr Tint trim{.92f,.91f,.84f,1};
constexpr Tint stone{.78f,.77f,.71f,1};
constexpr Tint roof{.78f,.82f,.80f,1};
constexpr Tint glass{.76f,.89f,.90f,1};
constexpr Tint metal{.57f,.63f,.62f,1};
constexpr Tint shutter{.41f,.49f,.43f,1};

Point Sub(const Point& a,const Point& b) { return {a[0]-b[0],a[1]-b[1],a[2]-b[2]}; }
Point Cross(const Point& a,const Point& b) {
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
float Dot(const Point& a,const Point& b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
Point Normal(const Point& a,const Point& b,const Point& c) {
    const auto n=Cross(Sub(b,a),Sub(c,a));
    const float length=std::sqrt(Dot(n,n));
    return {n[0]/length,n[1]/length,n[2]/length};
}
std::array<float,2> Uv(const Point& p,const Point& n) {
    if (std::abs(n[1])>=std::abs(n[0]) && std::abs(n[1])>=std::abs(n[2])) return {p[0],-p[2]};
    if (std::abs(n[2])>=std::abs(n[0])) return {n[2]<0?p[0]:-p[0],-p[1]};
    return {n[0]<0?-p[2]:p[2],-p[1]};
}
void Quad(MeshData& mesh,Point a,Point b,Point c,Point d,const Point& desired,const Tint& color) {
    if (Dot(Cross(Sub(b,a),Sub(c,a)),desired)<0) std::swap(b,d);
    const auto n=Normal(a,b,c);
    const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
    for (const auto& p:{a,b,c,d}) mesh.vertices.emplace_back(p,color,Uv(p,n),n);
    mesh.indices.insert(mesh.indices.end(),{base,base+1,base+2,base,base+2,base+3});
}
void Tri(MeshData& mesh,Point a,Point b,Point c,const Point& desired,const Tint& color) {
    if (Dot(Cross(Sub(b,a),Sub(c,a)),desired)<0) std::swap(b,c);
    const auto n=Normal(a,b,c);
    const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
    for (const auto& p:{a,b,c}) mesh.vertices.emplace_back(p,color,Uv(p,n),n);
    mesh.indices.insert(mesh.indices.end(),{base,base+1,base+2});
}
void Box(MeshData& mesh,Point lo,Point hi,const Tint& color) {
    const auto [x0,y0,z0]=lo; const auto [x1,y1,z1]=hi;
    Quad(mesh,{x0,y1,z0},{x1,y1,z0},{x1,y0,z0},{x0,y0,z0},{0,0,-1},color);
    Quad(mesh,{x1,y1,z1},{x0,y1,z1},{x0,y0,z1},{x1,y0,z1},{0,0,1},color);
    Quad(mesh,{x0,y1,z1},{x0,y1,z0},{x0,y0,z0},{x0,y0,z1},{-1,0,0},color);
    Quad(mesh,{x1,y1,z0},{x1,y1,z1},{x1,y0,z1},{x1,y0,z0},{1,0,0},color);
    Quad(mesh,{x0,y1,z0},{x0,y1,z1},{x1,y1,z1},{x1,y1,z0},{0,1,0},color);
    Quad(mesh,{x0,y0,z1},{x0,y0,z0},{x1,y0,z0},{x1,y0,z1},{0,-1,0},color);
}

struct Facade {
    int normalAxis;
    float sign,plane;
    [[nodiscard]] Point P(float along,float y,float depth) const {
        Point p{};
        p[normalAxis]=plane+sign*depth;
        p[normalAxis==0?2:0]=along;
        p[1]=y;
        return p;
    }
    [[nodiscard]] Point Outward() const {
        Point n{}; n[normalAxis]=sign; return n;
    }
    [[nodiscard]] Point Tangent(float signValue) const {
        Point n{}; n[normalAxis==0?2:0]=signValue; return n;
    }
};

// Physical clapboard profile: upper edge nearly flush, lower edge projects
// 3.8cm. Every course has closed ends and underside, avoiding thin one-sided
// silhouette gaps at grazing viewpoints or during shadow rendering.
void Board(MeshData& mesh,const Facade& facade,float a0,float a1,float y0,float y1) {
    if (a1-a0<.001f || y1-y0<.001f) return;
    const auto p=[&](float a,float y,float depth) { return facade.P(a,y,depth); };
    Quad(mesh,p(a0,y0,.038f),p(a1,y0,.038f),p(a1,y1,.006f),p(a0,y1,.006f),facade.Outward(),wood);
    auto inward=facade.Outward(); for (float& v:inward) v=-v;
    Quad(mesh,p(a0,y0,-.018f),p(a1,y0,-.018f),p(a1,y1,-.018f),p(a0,y1,-.018f),inward,wood);
    Quad(mesh,p(a0,y0,-.018f),p(a1,y0,-.018f),p(a1,y0,.038f),p(a0,y0,.038f),{0,-1,0},wood);
    Quad(mesh,p(a0,y1,-.018f),p(a1,y1,-.018f),p(a1,y1,.006f),p(a0,y1,.006f),{0,1,0},wood);
    Quad(mesh,p(a0,y0,-.018f),p(a0,y1,-.018f),p(a0,y1,.006f),p(a0,y0,.038f),facade.Tangent(-1),wood);
    Quad(mesh,p(a1,y0,-.018f),p(a1,y1,-.018f),p(a1,y1,.006f),p(a1,y0,.038f),facade.Tangent(1),wood);
}
void FacadeBlock(MeshData& mesh,const Facade& f,float a0,float a1,float y0,float y1,
        float nearDepth,float farDepth,const Tint& color) {
    const auto p=f.P(a0,y0,nearDepth),q=f.P(a1,y1,farDepth);
    Point lo{},hi{};
    for (std::size_t i=0;i<3;++i) { lo[i]=std::min(p[i],q[i]); hi[i]=std::max(p[i],q[i]); }
    Box(mesh,lo,hi,color);
}
void Window(SideAnnex& result,const Facade& f,float a0,float a1,float y0,float y1,bool shutters) {
    constexpr float border=.05f;
    for (float edge:{a0,a1})
        FacadeBlock(result.trim,f,edge-border,edge+border,y0-.035f,y1+.04f,-.02f,.085f,trim);
    FacadeBlock(result.trim,f,a0-border,a1+border,y0-.07f,y0+.025f,-.015f,.13f,trim);
    FacadeBlock(result.trim,f,a0-border,a1+border,y1-.025f,y1+.07f,-.015f,.09f,trim);
    FacadeBlock(result.glazing,f,a0+.005f,a1-.005f,y0+.005f,y1-.005f,-.075f,-.069f,glass);
    // Four reveals close the wall thickness around the actual aperture.
    Quad(result.trim,f.P(a0,y0,-.075f),f.P(a0,y1,-.075f),f.P(a0,y1,.012f),f.P(a0,y0,.012f),f.Tangent(1),trim);
    Quad(result.trim,f.P(a1,y0,-.075f),f.P(a1,y1,-.075f),f.P(a1,y1,.012f),f.P(a1,y0,.012f),f.Tangent(-1),trim);
    Quad(result.trim,f.P(a0,y0,-.075f),f.P(a1,y0,-.075f),f.P(a1,y0,.012f),f.P(a0,y0,.012f),{0,1,0},trim);
    Quad(result.trim,f.P(a0,y1,-.075f),f.P(a1,y1,-.075f),f.P(a1,y1,.012f),f.P(a0,y1,.012f),{0,-1,0},trim);
    const float center=(a0+a1)*.5f,rail=y0+(y1-y0)*.52f;
    FacadeBlock(result.trim,f,center-.017f,center+.017f,y0,y1,-.025f,.025f,trim);
    FacadeBlock(result.trim,f,a0,a1,rail-.017f,rail+.017f,-.025f,.025f,trim);
    if (shutters) {
        for (const float side:{-1.0f,1.0f}) {
            const float middle=(side<0?a0:a1)+side*.17f;
            FacadeBlock(result.timber,f,middle-.10f,middle+.10f,y0,y1,.045f,.085f,shutter);
            for (float y=y0+.055f;y<y1-.025f;y+=.11f)
                FacadeBlock(result.trim,f,middle-.09f,middle+.09f,y,y+.023f,.086f,.103f,shutter);
        }
    }
}
void WeatherboardWall(SideAnnex& result,const Facade& facade,float a0,float a1,
        bool window,float windowCenter,float windowWidth,bool shutters=false) {
    constexpr float y0=.95f,y1=1.72f;
    const float opening0=windowCenter-windowWidth*.5f,opening1=windowCenter+windowWidth*.5f;
    for (float bottom=.18f;bottom<kAnnexWallHeight-.001f;bottom+=.16f) {
        const float top=std::min(bottom+.16f,kAnnexWallHeight);
        if (!window || top<=y0 || bottom>=y1) Board(result.timber,facade,a0,a1,bottom,top);
        else {
            const float cutLow=std::max(bottom,y0),cutHigh=std::min(top,y1);
            Board(result.timber,facade,a0,opening0,cutLow,cutHigh);
            Board(result.timber,facade,opening1,a1,cutLow,cutHigh);
            Board(result.timber,facade,a0,a1,bottom,cutLow);
            Board(result.timber,facade,a0,a1,cutHigh,top);
        }
    }
    if (window) Window(result,facade,opening0,opening1,y0,y1,shutters);
}

void RoofSlab(MeshData& mesh,const std::array<Point,4>& top) {
    std::array<Point,4> low=top;
    for (auto& p:low) p[1]-=.065f;
    Quad(mesh,top[0],top[1],top[2],top[3],{0,1,0},roof);
    Quad(mesh,low[0],low[1],low[2],low[3],{0,-1,0},roof);
    Point center{};
    for (const auto& p:top) for (std::size_t i=0;i<3;++i) center[i]+=p[i]*.25f;
    for (std::size_t edge=0;edge<4;++edge) {
        const auto next=(edge+1)%4;
        const Point out{(top[edge][0]+top[next][0])*.5f-center[0],0,
            (top[edge][2]+top[next][2])*.5f-center[2]};
        Quad(mesh,top[edge],top[next],low[next],low[edge],out,roof);
    }
}
void RoofCap(SideAnnex& result,const Facade& facade,float a0,float a1,float h0,float h1) {
    Quad(result.timber,facade.P(a0,kAnnexWallHeight,0),facade.P(a1,kAnnexWallHeight,0),
        facade.P(a1,h1,0),facade.P(a0,h0,0),facade.Outward(),wood);
    // A continuous narrow fascia emphasizes the change of silhouette.
    Quad(result.trim,facade.P(a0,h0-.085f,.025f),facade.P(a1,h1-.085f,.025f),
        facade.P(a1,h1+.012f,.025f),facade.P(a0,h0+.012f,.025f),facade.Outward(),trim);
}
void Gutter(SideAnnex& result,const Facade& facade,float a0,float a1,float y,float pipeAlong) {
    // Open U profile instead of a solid rectangular strip. The downpipe has a
    // modest shoe at the bottom, ending on the plinth rather than below ground.
    FacadeBlock(result.metal,facade,a0,a1,y-.055f,y-.038f,0,.105f,metal);
    FacadeBlock(result.metal,facade,a0,a1,y-.038f,y+.025f,0,.014f,metal);
    FacadeBlock(result.metal,facade,a0,a1,y-.038f,y+.025f,.091f,.105f,metal);
    FacadeBlock(result.metal,facade,pipeAlong-.028f,pipeAlong+.028f,.14f,y-.035f,.058f,.114f,metal);
    FacadeBlock(result.metal,facade,pipeAlong-.030f,pipeAlong+.030f,.12f,.18f,.058f,.22f,metal);
    for (float bandY:{.50f,1.40f})
        FacadeBlock(result.metal,facade,pipeAlong-.041f,pipeAlong+.041f,bandY,bandY+.026f,.045f,.121f,metal);
}
} // namespace

Result<SideAnnex> MakeSideAnnex(DirectX::XMFLOAT3 size,unsigned variation) {
    for (float value:{size.x,size.y,size.z})
        if (!std::isfinite(value)) return MakeError(ErrorCode::InvalidArgument,"Side annex dimensions must be finite.");
    if (size.x<8 || size.x>40 || size.y<3.1f || size.y>15 || size.z<6 || size.z>40)
        return MakeError(ErrorCode::OutOfRange,"Side annex requires a house 8..40m wide, 3.1..15m tall and 6..40m deep.");
    const unsigned style=variation%3;
    const float inner=size.x*.5f,outer=inner+kAnnexWidth;
    constexpr float front=kAnnexCenterZ-kAnnexDepth*.5f,back=kAnnexCenterZ+kAnnexDepth*.5f;
    SideAnnex result;
    result.solidBounds={{inner,0,front},{outer,kAnnexWallHeight,back}};
    Box(result.masonry,{inner-.02f,-.035f,front-.06f},{outer+.065f,.18f,back+.06f},stone);
    Box(result.trim,{inner-.015f,.175f,front-.035f},{outer+.035f,.22f,back+.035f},trim);
    WeatherboardWall(result,{0,1,outer},front,back,true,kAnnexCenterZ,style==1?1.15f:.80f,style==2);
    WeatherboardWall(result,{2,-1,front},inner,outer,style==1,inner+kAnnexWidth*.5f,.62f);
    WeatherboardWall(result,{2,1,back},inner,outer,false,0,0);
    WeatherboardWall(result,{0,-1,inner},front,back,false,0,0);
    for (float x:{inner,outer}) for (float z:{front,back})
        Box(result.trim,{x-.043f,.18f,z-.043f},{x+.043f,kAnnexWallHeight+.035f,z+.043f},trim);

    if (style==0) {
        const auto height=[&](float x) { return 2.64f-.40f*(x-inner)/kAnnexWidth; };
        for (const auto f:{Facade{2,-1,front},Facade{2,1,back}})
            RoofCap(result,f,inner,outer,height(inner),height(outer));
        RoofCap(result,{0,1,outer},front,back,height(outer),height(outer));
        RoofCap(result,{0,-1,inner},front,back,height(inner),height(inner));
        const float x0=inner-.045f,x1=outer+.16f,z0=front-.14f,z1=back+.14f;
        RoofSlab(result.roof,{{{x0,height(x0),z0},{x1,height(x1),z0},{x1,height(x1),z1},{x0,height(x0),z1}}});
        Gutter(result,{0,1,outer+.16f},front-.14f,back+.14f,height(x1)-.01f,back-.10f);
    } else if (style==1) {
        constexpr float eave=2.30f,ridge=2.86f;
        for (const auto f:{Facade{0,-1,inner},Facade{0,1,outer}}) {
            RoofCap(result,f,front,back,eave,eave);
            Tri(result.timber,f.P(front,eave,0),f.P(kAnnexCenterZ,ridge,0),f.P(back,eave,0),f.Outward(),wood);
        }
        for (const auto f:{Facade{2,-1,front},Facade{2,1,back}}) RoofCap(result,f,inner,outer,eave,eave);
        const float x0=inner-.045f,x1=outer+.16f,z0=front-.14f,z1=back+.14f;
        constexpr float outerHeight=eave-.14f*(ridge-eave)/(kAnnexDepth*.5f);
        RoofSlab(result.roof,{{{x0,outerHeight,z0},{x1,outerHeight,z0},{x1,ridge,kAnnexCenterZ},{x0,ridge,kAnnexCenterZ}}});
        RoofSlab(result.roof,{{{x0,ridge,kAnnexCenterZ},{x1,ridge,kAnnexCenterZ},{x1,outerHeight,z1},{x0,outerHeight,z1}}});
        for (const auto f:{Facade{2,-1,front-.14f},Facade{2,1,back+.14f}})
            Gutter(result,f,inner-.045f,outer+.16f,outerHeight-.01f,outer+.09f);
    } else {
        const auto height=[&](float z) { return 2.28f+.35f*(z-front)/kAnnexDepth; };
        for (const auto f:{Facade{0,-1,inner},Facade{0,1,outer}})
            RoofCap(result,f,front,back,height(front),height(back));
        RoofCap(result,{2,-1,front},inner,outer,height(front),height(front));
        RoofCap(result,{2,1,back},inner,outer,height(back),height(back));
        const float x0=inner-.045f,x1=outer+.16f,z0=front-.14f,z1=back+.14f;
        RoofSlab(result.roof,{{{x0,height(z0),z0},{x1,height(z0),z0},{x1,height(z1),z1},{x0,height(z1),z1}}});
        Gutter(result,{2,-1,front-.14f},inner-.045f,outer+.16f,height(z0)-.01f,outer+.08f);
        // A meter and tidy service conduit identify an everyday utility wing.
        FacadeBlock(result.metal,{2,1,back},outer-.47f,outer-.20f,.82f,1.19f,.042f,.12f,metal);
        FacadeBlock(result.metal,{2,1,back},outer-.35f,outer-.32f,.18f,.82f,.062f,.091f,metal);
    }
    return result;
}
} // namespace hollow::game::neighborhood
