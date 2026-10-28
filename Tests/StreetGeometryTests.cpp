#include "Game/StreetGeometry.h"
#include "TestSupport.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

using namespace hollow;
using namespace hollow::test;
namespace {
using Point=std::array<float,3>;
Point Sub(const Point& a,const Point& b) { return {a[0]-b[0],a[1]-b[1],a[2]-b[2]}; }
Point Cross(const Point& a,const Point& b) {
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
float Dot(const Point& a,const Point& b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
void Valid(const MeshData& mesh) {
    RequireOk(ValidateMeshData(mesh));
    for (const auto& vertex:mesh.vertices) RequireNear(Dot(vertex.normal,vertex.normal),1,1e-5,"unit outward normal");
    for (std::size_t i=0;i<mesh.indices.size();i+=3) {
        const auto& a=mesh.vertices[mesh.indices[i]];
        const auto& b=mesh.vertices[mesh.indices[i+1]];
        const auto& c=mesh.vertices[mesh.indices[i+2]];
        const auto area=Cross(Sub(b.position,a.position),Sub(c.position,a.position));
        Require(Dot(area,area)>1e-19f,"nondegenerate triangle");
        Require(Dot(area,a.normal)>0 && Dot(area,b.normal)>0 && Dot(area,c.normal)>0,"all normals agree with winding");
    }
}
} // namespace

HOLLOW_TEST(StreetUtilitySpan_HasThreeSaggingMetricCablesWithCorrectAnchorHeights) {
    constexpr float length=24,height=8.4f,sag=.65f;
    const auto mesh=game::street::MakeUtilitySpan(length,height,sag).Value();
    const auto repeated=game::street::MakeUtilitySpan(length,height,sag).Value();
    Valid(mesh);
    RequireEqual(mesh.indices,repeated.indices,"stable cable topology");
    constexpr std::size_t rings=13,sides=7,wireVertices=rings*sides+14;
    for (std::size_t wire=0;wire<3;++wire) {
        for (std::size_t ring=0;ring<rings;++ring) {
            Point center{0,0,0};
            for (std::size_t side=0;side<6;++side) {
                const auto& vertex=mesh.vertices[wire*wireVertices+ring*sides+side];
                for (std::size_t axis=0;axis<3;++axis) center[axis]+=vertex.position[axis]/6;
                RequireEqual(vertex.position,repeated.vertices[wire*wireVertices+ring*sides+side].position,"stable cable geometry");
            }
            const float t=static_cast<float>(ring)/12;
            RequireNear(center[0],-.55f+static_cast<float>(wire)*.55f,1e-5,"parallel wire offset");
            RequireNear(center[1],height-4*sag*t*(1-t),1e-5,"centerline follows downward parabola and reaches both anchors");
            RequireNear(center[2],length*t,1e-5,"span runs between the intended poles");
        }
        const auto& first=mesh.vertices[wire*wireVertices];
        const auto& last=mesh.vertices[wire*wireVertices+12*sides];
        Require(last.uv[1]-first.uv[1]>length,"UVs follow the curved cable length instead of stretching between poles");
    }
    Valid(game::street::MakeUtilitySpan(.25f,.5f,.05f).Value());
    Valid(game::street::MakeUtilitySpan(25,8.4f,0).Value());
}

HOLLOW_TEST(StreetKerb_HasRealChamfersAndKeepsAWalkableLowHeight) {
    constexpr float length=5.75f;
    const auto mesh=game::street::MakeKerb(length).Value();
    Valid(mesh);
    const auto box=ComputeBounds(mesh.vertices);
    RequireNear(box.min.x,-.08f,1e-6,"kerb width left"); RequireNear(box.max.x,.08f,1e-6,"kerb width right");
    RequireNear(box.min.y,0,1e-6,"base grounded"); RequireNear(box.max.y,.09f,1e-6,"small curb height");
    RequireNear(box.min.z,0,1e-6,"start anchored at origin"); RequireNear(box.max.z,length,1e-6,"exact run length");
    bool chamfer=false,metricLength=false;
    for (const auto& a:mesh.vertices) {
        chamfer=chamfer || (std::abs(a.normal[0])>.5f && a.normal[1]>.5f);
        for (const auto& b:mesh.vertices) {
            if (a.normal==Point{0,1,0} && a.normal==b.normal && a.position[0]==b.position[0]
                    && std::abs(a.position[2]-b.position[2])>length-.01f) {
                RequireNear(std::abs(a.uv[1]-b.uv[1]),length,1e-5,"kerb UVs repeat per meter");
                metricLength=true;
            }
        }
    }
    Require(chamfer && metricLength,"chamfer and metric top surface are present");
}

HOLLOW_TEST(StreetRaisedBed_HasASeparateRecessedSoilSurfaceInsideTheTimberBorder) {
    for (float height:{.12f,.45f,1.2f}) {
        const auto bed=game::street::MakeRaisedBed(2.4f,1.1f,height).Value();
        Valid(bed.border); Valid(bed.soil);
        const auto border=ComputeBounds(bed.border.vertices),soil=ComputeBounds(bed.soil.vertices);
        RequireNear(border.min.x,-1.2f,1e-6,"centered planter footprint");
        RequireNear(border.max.y,height,1e-6,"border declared height");
        RequireNear(soil.max.y,height-.06f,1e-6,"soil recessed below rim");
        Require(soil.min.x>border.min.x+.065f && soil.max.x<border.max.x-.065f,"soil remains inside both end boards");
        Require(soil.min.z>border.min.z+.065f && soil.max.z<border.max.z-.065f,"soil remains inside both side boards");
        for (const auto& vertex:bed.border.vertices)
            Require(std::abs(vertex.position[0])>1.1f || std::abs(vertex.position[2])>.45f,"timber border leaves a real soil cavity");
    }
}

HOLLOW_TEST(StreetPieces_RejectDegenerateAndNonFiniteParameters) {
    Require(!game::street::MakeUtilitySpan(0),"zero wire span rejected");
    Require(!game::street::MakeUtilitySpan(2,1,1.5f),"sag under ground rejected");
    Require(!game::street::MakeUtilitySpan(20,8,-1),"inverted sag rejected");
    Require(!game::street::MakeKerb(std::numeric_limits<float>::infinity()),"infinite curb rejected");
    Require(!game::street::MakeKerb(-1),"negative curb length rejected");
    Require(!game::street::MakeRaisedBed(.05f,1),"border cannot consume the whole bed");
    Require(!game::street::MakeRaisedBed(1,1,0),"flat planter rejected");
    Require(!game::street::MakeRaisedBed(1,std::numeric_limits<float>::quiet_NaN()),"nonfinite planter rejected");
}

int main(int argc,char** argv) { return RunAll("HollowStreetGeometryTests",argc,argv); }
