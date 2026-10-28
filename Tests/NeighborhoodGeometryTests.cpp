#include "Game/NeighborhoodGeometry.h"
#include "TestSupport.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

using namespace hollow;
using namespace hollow::test;

namespace {
using Point=std::array<float,3>;
using Annex=game::neighborhood::SideAnnex;
std::array<const MeshData*,6> Buckets(const Annex& annex) {
    return {&annex.timber,&annex.trim,&annex.roof,&annex.glazing,&annex.masonry,&annex.metal};
}
Point Sub(const Point& a,const Point& b) { return {a[0]-b[0],a[1]-b[1],a[2]-b[2]}; }
Point Cross(const Point& a,const Point& b) {
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
float Dot(const Point& a,const Point& b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }

// Project triangles onto an exterior facade. The strict plane band excludes
// the adjoining house wall and the perpendicular front/rear return walls.
bool SideCovers(const MeshData& mesh,float outsideX,float z,float y) {
    const Point point{outsideX,y,z};
    for (std::size_t i=0;i<mesh.indices.size();i+=3) {
        const auto& a=mesh.vertices[mesh.indices[i]].position;
        const auto& b=mesh.vertices[mesh.indices[i+1]].position;
        const auto& c=mesh.vertices[mesh.indices[i+2]].position;
        if (a[0]<outsideX-.12f || b[0]<outsideX-.12f || c[0]<outsideX-.12f) continue;
        const auto n=Cross(Sub(b,a),Sub(c,a));
        if (std::abs(n[0])<1e-8f) continue;
        const float ab=Cross(Sub(b,a),Sub(point,a))[0];
        const float bc=Cross(Sub(c,b),Sub(point,b))[0];
        const float ca=Cross(Sub(a,c),Sub(point,c))[0];
        if ((ab>=-1e-7f && bc>=-1e-7f && ca>=-1e-7f)
                || (ab<=1e-7f && bc<=1e-7f && ca<=1e-7f)) return true;
    }
    return false;
}
}

HOLLOW_TEST(SideAnnex_HasDeterministicNondegenerateOutwardMeshBuckets) {
    for (unsigned variant=0;variant<3;++variant) {
        const auto first=game::neighborhood::MakeSideAnnex({10,3.6f,9},variant).Value();
        const auto second=game::neighborhood::MakeSideAnnex({10,3.6f,9},variant).Value();
        const auto a=Buckets(first),b=Buckets(second);
        for (std::size_t part=0;part<a.size();++part) {
            const auto& mesh=*a[part];
            RequireOk(ValidateMeshData(mesh));
            RequireEqual(mesh.indices,b[part]->indices,"annex topology is stable");
            RequireEqual(mesh.vertices.size(),b[part]->vertices.size(),"annex vertex count is stable");
            for (std::size_t i=0;i<mesh.vertices.size();++i) {
                const auto& vertex=mesh.vertices[i];
                RequireEqual(vertex.position,b[part]->vertices[i].position,"stable metric coordinates");
                RequireEqual(vertex.uv,b[part]->vertices[i].uv,"stable facade mapping");
                RequireEqual(vertex.normal,b[part]->vertices[i].normal,"stable normals");
                RequireNear(Dot(vertex.normal,vertex.normal),1,2e-5,"unit normal");
            }
            for (std::size_t i=0;i<mesh.indices.size();i+=3) {
                const auto& v0=mesh.vertices[mesh.indices[i]];
                const auto& v1=mesh.vertices[mesh.indices[i+1]];
                const auto& v2=mesh.vertices[mesh.indices[i+2]];
                const auto area=Cross(Sub(v1.position,v0.position),Sub(v2.position,v0.position));
                Require(Dot(area,area)>1e-15f,"every triangle has physical area");
                for (const auto* vertex:{&v0,&v1,&v2})
                    Require(Dot(area,vertex->normal)>0,"normal agrees with outward winding");
            }
        }
    }
}

HOLLOW_TEST(SideAnnex_UsesAnActualSideWindowAndSeparateRecessedGlazing) {
    constexpr float outside=5+game::neighborhood::kAnnexWidth;
    for (unsigned variant=0;variant<3;++variant) {
        const auto annex=game::neighborhood::MakeSideAnnex({10,3.6f,9},variant).Value();
        for (float z:{.16f,.44f}) for (float y:{1.12f,1.56f}) {
            Require(!SideCovers(annex.timber,outside,z,y),"weatherboard courses leave window aperture open");
            Require(SideCovers(annex.glazing,outside,z,y),"recessed pane closes the window aperture");
        }
        Require(SideCovers(annex.timber,outside,-.93f,1.18f),"timber enclosure remains beside the window");
        Require(SideCovers(annex.timber,outside,.30f,.58f),"timber enclosure remains below the window");
        bool sidePane=false;
        for (const auto& vertex:annex.glazing.vertices) {
            if (vertex.position[0]<outside-.12f) continue;
            Require(vertex.position[0]<=outside-.068f,"glass sits behind the clapboard face");
            sidePane=true;
        }
        Require(sidePane,"separate glass material has a real recessed side pane");
    }
}

HOLLOW_TEST(SideAnnex_FitsReservedGardenAndNeverTouchesTheOriginalFrontDoorApproach) {
    for (const auto size:{DirectX::XMFLOAT3{8,3.1f,6},DirectX::XMFLOAT3{10,3.6f,9},
            DirectX::XMFLOAT3{14,5,11}}) for (unsigned variant=0;variant<3;++variant) {
        const auto annex=game::neighborhood::MakeSideAnnex(size,variant).Value();
        const float side=size.x*.5f;
        RequireNear(annex.solidBounds.min.x,side,1e-6,"solid extension begins at existing side wall");
        RequireNear(annex.solidBounds.max.x,side+1.55f,1e-6,"solid extension is 1.55m wide");
        RequireNear(annex.solidBounds.min.z,-1.2f,1e-6,"solid extension front");
        RequireNear(annex.solidBounds.max.z,1.8f,1e-6,"solid extension back");
        RequireNear(annex.solidBounds.max.y,2.2f,1e-6,"collider records the closed enclosure height");
        for (const auto* mesh:Buckets(annex)) for (const auto& vertex:mesh->vertices) {
            const auto& p=vertex.position;
            Require(p[0]>=side-.05f && p[0]<=side+1.931f,"eaves and drain shoe fit the reserved side garden");
            Require(p[2]>=-1.57f && p[2]<=2.17f,"all trim is local to the side extension");
            Require(p[1]>=-.036f && p[1]<=2.861f,"enclosure is grounded and remains under the house eaves");
            Require(p[0]>-.10f*size.x+.65f,"front entrance corridor is untouched");
            Require(p[2]>-size.z*.5f+.35f,"original front porch and its approach remain clear");
        }
    }
}

HOLLOW_TEST(SideAnnex_ChangesRoofSilhouetteAndUsesMetricFacadeUvs) {
    const auto lean=game::neighborhood::MakeSideAnnex({10,3.6f,9},0).Value();
    const auto gable=game::neighborhood::MakeSideAnnex({10,3.6f,9},1).Value();
    const auto shed=game::neighborhood::MakeSideAnnex({10,3.6f,9},2).Value();
    Require(ComputeBounds(gable.roof.vertices).max.y>ComputeBounds(lean.roof.vertices).max.y+.19f,
        "cross gable has an independently recognizable ridge");
    bool sideSlope=false,rearSlope=false;
    for (const auto& vertex:lean.roof.vertices)
        sideSlope=sideSlope || (vertex.normal[1]>.9f && vertex.normal[0]>.1f && std::abs(vertex.normal[2])<1e-5f);
    for (const auto& vertex:shed.roof.vertices)
        rearSlope=rearSlope || (vertex.normal[1]>.9f && vertex.normal[2]<-.1f && std::abs(vertex.normal[0])<1e-5f);
    Require(sideSlope && rearSlope,"shed variations change the direction of the physical roof pitch");
    std::size_t checked=0;
    for (const auto* mesh:Buckets(gable)) for (std::size_t i=0;i<mesh->indices.size();i+=3) {
        const auto& a=mesh->vertices[mesh->indices[i]];
        if (std::abs(a.normal[0])<.99999f && std::abs(a.normal[2])<.99999f) continue;
        for (std::size_t corner=1;corner<3;++corner) {
            const auto& b=mesh->vertices[mesh->indices[i+corner]];
            const auto delta=Sub(b.position,a.position);
            const float du=b.uv[0]-a.uv[0],dv=b.uv[1]-a.uv[1];
            RequireNear(std::hypot(du,dv),std::sqrt(Dot(delta,delta)),2e-5,"orthogonal facade surfaces retain metre texture density");
            if (std::abs(delta[1])>.01f) Require(dv*delta[1]<0,"vertical surface texture stays upright");
            ++checked;
        }
    }
    Require(checked>100,"window reveals and trim mapping were inspected");
    const auto repeated=game::neighborhood::MakeSideAnnex({10,3.6f,9},4).Value();
    RequireEqual(repeated.roof.indices,gable.roof.indices,"variation is deterministically bounded to three designs");
}

HOLLOW_TEST(SideAnnex_RejectsInvalidOrUnsupportedHostDimensions) {
    Require(!game::neighborhood::MakeSideAnnex({7.9f,3.6f,9}),"unsupported narrow shell rejected");
    Require(!game::neighborhood::MakeSideAnnex({10,3.0f,9}),"unsupported low eaves rejected");
    Require(!game::neighborhood::MakeSideAnnex({10,3.6f,5.9f}),"unsupported short shell rejected");
    Require(!game::neighborhood::MakeSideAnnex({41,3.6f,9}),"unsupported oversized shell rejected");
    Require(!game::neighborhood::MakeSideAnnex({10,std::numeric_limits<float>::infinity(),9}),"nonfinite dimensions rejected");
    Require(!game::neighborhood::MakeSideAnnex({10,3.6f,std::numeric_limits<float>::quiet_NaN()}),"NaN dimensions rejected");
}

int main(int argc,char** argv) { return RunAll("HollowNeighborhoodGeometryTests",argc,argv); }
