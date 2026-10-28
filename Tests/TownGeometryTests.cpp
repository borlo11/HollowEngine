#include "Game/TownGeometry.h"
#include "TestSupport.h"

#include <array>
#include <cmath>
#include <limits>

using namespace hollow;
using namespace hollow::test;

namespace {
using Point = std::array<float,3>;
Point Sub(const Point& a,const Point& b) { return {a[0]-b[0],a[1]-b[1],a[2]-b[2]}; }
Point Cross(const Point& a,const Point& b) {
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
float Dot(const Point& a,const Point& b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }

// Ray through the facade catches recessed surfaces too, including unintended
// walls behind an opening. Ignore floor/side triangles parallel to the ray.
bool FacadeCovers(const MeshData& mesh,float x,float y) {
    const Point point{x,y,-.5f};
    for (std::size_t i=0;i<mesh.indices.size();i+=3) {
        const auto& a=mesh.vertices[mesh.indices[i]].position;
        const auto& b=mesh.vertices[mesh.indices[i+1]].position;
        const auto& c=mesh.vertices[mesh.indices[i+2]].position;
        if (a[2]>-.44f || b[2]>-.44f || c[2]>-.44f) continue;
        const auto n=Cross(Sub(b,a),Sub(c,a));
        if (std::abs(n[2])<1e-8f) continue;
        const float ab=Cross(Sub(b,a),Sub(point,a))[2];
        const float bc=Cross(Sub(c,b),Sub(point,b))[2];
        const float ca=Cross(Sub(a,c),Sub(point,c))[2];
        if ((ab>=-1e-8f && bc>=-1e-8f && ca>=-1e-8f)
                || (ab<=1e-8f && bc<=1e-8f && ca<=1e-8f)) return true;
    }
    return false;
}
void Bounds(const MeshData& mesh,const Point& low,const Point& high) {
    const auto box=ComputeBounds(mesh.vertices);
    RequireNear(box.min.x,low[0],1e-5,"minimum X");
    RequireNear(box.min.y,low[1],1e-5,"minimum Y");
    RequireNear(box.min.z,low[2],1e-5,"minimum Z");
    RequireNear(box.max.x,high[0],1e-5,"maximum X");
    RequireNear(box.max.y,high[1],1e-5,"maximum Y");
    RequireNear(box.max.z,high[2],1e-5,"maximum Z");
}
} // namespace

HOLLOW_TEST(TownPieces_AreStableValidMeshesWithoutDegenerateFaces) {
    using Factory=MeshData(*)();
    const std::array<Factory,4> factories{game::town::MakeStorefrontShell,
        game::town::MakeStorefrontGlazing,game::town::MakeShopAwning,game::town::MakeStreetLamp};
    for (const auto factory:factories) {
        const auto mesh=factory(),again=factory();
        RequireOk(ValidateMeshData(mesh));
        RequireEqual(mesh.indices,again.indices,"stable index data");
        RequireEqual(mesh.vertices.size(),again.vertices.size(),"stable vertex count");
        for (std::size_t i=0;i<mesh.vertices.size();++i) {
            const auto& vertex=mesh.vertices[i];
            RequireEqual(vertex.position,again.vertices[i].position,"stable position");
            RequireEqual(vertex.uv,again.vertices[i].uv,"stable UV");
            RequireEqual(vertex.normal,again.vertices[i].normal,"stable normal");
            RequireEqual(vertex.color,again.vertices[i].color,"stable tint");
            RequireNear(Dot(vertex.normal,vertex.normal),1,1e-5,"normal has unit length");
        }
        for (std::size_t i=0;i<mesh.indices.size();i+=3) {
            const auto& a=mesh.vertices[mesh.indices[i]];
            const auto& b=mesh.vertices[mesh.indices[i+1]];
            const auto& c=mesh.vertices[mesh.indices[i+2]];
            const Point cross=Cross(Sub(b.position,a.position),Sub(c.position,a.position));
            Require(Dot(cross,cross)>1e-17f,"triangle has area");
            Require(Dot(cross,a.normal)>0,"first normal agrees with winding");
            Require(Dot(cross,b.normal)>0,"second normal agrees with winding");
            Require(Dot(cross,c.normal)>0,"third normal agrees with winding");
        }
    }
}

HOLLOW_TEST(TownStorefront_HasUsableCentralEntranceAndSeparateRecessedGlass) {
    const auto shell=game::town::MakeStorefrontShell();
    const auto glazing=game::town::MakeStorefrontGlazing();
    Bounds(shell,{-.5f,0,-.5f},{.5f,1,.5f});
    for (float x:{-.075f,0.0f,.075f}) {
        Require(!FacadeCovers(shell,x,.3f),"front entrance is a real hole");
        Require(!FacadeCovers(glazing,x,.3f),"glazing leaves entrance open");
    }
    for (float x:{-.35f,.35f}) {
        Require(!FacadeCovers(shell,x,.4f),"display window is open in shell");
        Require(FacadeCovers(glazing,x,.4f),"display window receives separate glass");
        Require(FacadeCovers(shell,x,.12f),"masonry remains beneath shop window");
        Require(FacadeCovers(shell,x,.83f),"commercial sign band remains above window");
    }
    Require(FacadeCovers(shell,0,.84f),"centered doorway has a masonry header");
    const auto glassBounds=ComputeBounds(glazing.vertices);
    Require(glassBounds.min.z>-.5f,"window glass is recessed behind masonry");
}

HOLLOW_TEST(TownAwning_ShedsTowardStreetAndKeepsItsCanopyVisibleFromBothSides) {
    const auto mesh=game::town::MakeShopAwning();
    Bounds(mesh,{-.5f,0,-.5f},{.5f,.22f,.5f});
    bool hasRoof=false,hasUnderside=false,hasValance=false;
    for (const auto& vertex:mesh.vertices) {
        if (vertex.normal[1]>.9f && vertex.normal[2]<-.05f) {
            hasRoof=true;
            RequireNear(vertex.position[1],.16f+vertex.position[2]*.12f,1e-6,
                "canopy rises from street toward wall");
        }
        hasUnderside=hasUnderside || vertex.normal[1]<-.9f;
        hasValance=hasValance || (vertex.position[2]==-.5f && vertex.position[1]<.01f);
    }
    Require(hasRoof && hasUnderside && hasValance,"awnings contain roof, underside and hanging edge");
}

HOLLOW_TEST(TownLamp_HasGroundedBaseAndDownwardStreetFacingLuminaire) {
    const auto mesh=game::town::MakeStreetLamp();
    Bounds(mesh,{-.28f,0,-1.20f},{.28f,5.25f,.22f});
    bool lens=false,curve=false;
    for (const auto& vertex:mesh.vertices) {
        lens=lens || (vertex.color[0]>.95f && vertex.normal[1]<-.9f && vertex.position[2]<-.7f);
        curve=curve || (vertex.position[1]>4.9f && vertex.position[2]<-.2f && vertex.position[2]>-.7f);
    }
    Require(lens,"lamp has a downward visible warm lens");
    Require(curve,"lamp arm curves over the road");
}

HOLLOW_TEST(TownMetricUvs_KeepTextureDensityOnEveryScaledFacadeAndPreserveGeometry) {
    const auto source=MakeBoxMeshData({-.5f,0,-.5f},{.5f,1,.5f}).Value();
    for (const DirectX::XMFLOAT3 scale:{DirectX::XMFLOAT3{12,4.2f,9},
            DirectX::XMFLOAT3{7,3,11},DirectX::XMFLOAT3{-8,2.5f,6}}) {
        constexpr float tile=1.25f;
        auto mapped=source;
        RequireOk(game::town::ApplyMetreUvs(mapped,scale,tile));
        RequireEqual(mapped.indices,source.indices,"UV remapping preserves topology and winding");
        for (std::size_t i=0;i<source.vertices.size();++i) {
            RequireEqual(mapped.vertices[i].position,source.vertices[i].position,"UV mapping preserves geometry");
            RequireEqual(mapped.vertices[i].normal,source.vertices[i].normal,"UV mapping preserves normals");
            RequireEqual(mapped.vertices[i].color,source.vertices[i].color,"UV mapping preserves tint");
        }
        for (std::size_t i=0;i<mapped.indices.size();i+=3) {
            const auto& a=mapped.vertices[mapped.indices[i]];
            const auto& b=mapped.vertices[mapped.indices[i+1]];
            const auto& c=mapped.vertices[mapped.indices[i+2]];
            for (const auto* end:{&b,&c}) {
                const float dx=(end->position[0]-a.position[0])*scale.x;
                const float dy=(end->position[1]-a.position[1])*scale.y;
                const float dz=(end->position[2]-a.position[2])*scale.z;
                const float du=end->uv[0]-a.uv[0],dv=end->uv[1]-a.uv[1];
                RequireNear(std::sqrt(du*du+dv*dv)*tile,std::sqrt(dx*dx+dy*dy+dz*dz),1e-5,
                    "every facade edge retains the chosen meters per tile, including mirrored scales");
            }
            // Seen from outside, the image rises with world Y on vertical facades.
            if (std::abs(a.normal[1])<.1f) {
                for (const auto* end:{&b,&c}) {
                    const float rise=(end->position[1]-a.position[1])*scale.y;
                    if (std::abs(rise)>.1f)
                        Require((end->uv[1]-a.uv[1])*rise<0,"vertical material remains upright on opposite facades");
                    const float dx=(end->position[0]-a.position[0])*scale.x;
                    const float dz=(end->position[2]-a.position[2])*scale.z;
                    const float outwardX=a.normal[0]/scale.x,outwardZ=a.normal[2]/scale.z;
                    const float rightward=std::abs(a.normal[2])>.9f
                        ?(outwardZ<0?dx:-dx):(outwardX<0?-dz:dz);
                    if (std::abs(rightward)>.1f)
                        Require((end->uv[0]-a.uv[0])*rightward>0,"opposite facade image reads left to right from outside");
                }
            }
        }
    }
}

HOLLOW_TEST(TownMetricUvs_RejectInvalidParametersWithoutPartialMutation) {
    const auto source=game::town::MakeStorefrontShell();
    for (const DirectX::XMFLOAT3 scale:{DirectX::XMFLOAT3{0,4,9},
            DirectX::XMFLOAT3{1,std::numeric_limits<float>::infinity(),1}}) {
        auto mesh=source;
        Require(!game::town::ApplyMetreUvs(mesh,scale),"invalid object scale rejected");
        for (std::size_t i=0;i<mesh.vertices.size();++i)
            RequireEqual(mesh.vertices[i].uv,source.vertices[i].uv,"failed remap leaves all UVs untouched");
    }
    for (float tile:{0.0f,-1.0f,std::numeric_limits<float>::quiet_NaN()}) {
        auto mesh=source;
        Require(!game::town::ApplyMetreUvs(mesh,{12,4,9},tile),"invalid tile size rejected");
        RequireEqual(mesh.vertices.front().uv,source.vertices.front().uv,"failed remap preserves original UV");
    }
}

int main(int argc,char** argv) { return hollow::test::RunAll("HollowTownGeometryTests",argc,argv); }
