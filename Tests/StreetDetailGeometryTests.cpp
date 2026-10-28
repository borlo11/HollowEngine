#include "Game/StreetDetailGeometry.h"
#include "TestSupport.h"

#include <array>
#include <cmath>
#include <limits>

using namespace hollow;
using namespace hollow::test;

namespace {
using Point=std::array<float,3>;
Point Sub(Point a,Point b) { return {a[0]-b[0],a[1]-b[1],a[2]-b[2]}; }
Point Cross(Point a,Point b) {
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
float Dot(Point a,Point b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
void CheckSurface(const MeshData& mesh) {
    RequireOk(ValidateMeshData(mesh));
    for (const auto& vertex:mesh.vertices)
        RequireNear(Dot(vertex.normal,vertex.normal),1,1e-5,"normal is unit length");
    for (std::size_t i=0;i<mesh.indices.size();i+=3) {
        const auto& a=mesh.vertices[mesh.indices[i]];
        const auto& b=mesh.vertices[mesh.indices[i+1]];
        const auto& c=mesh.vertices[mesh.indices[i+2]];
        const auto n=Cross(Sub(b.position,a.position),Sub(c.position,a.position));
        Require(Dot(n,n)>1e-17f,"triangle has nonzero area");
        for (const auto* vertex:{&a,&b,&c})
            Require(Dot(n,vertex->normal)>0,"normal agrees with triangle winding");
    }
}
bool CoversXY(const MeshData& mesh,float x,float y) {
    const Point p{x,y,0};
    for (std::size_t i=0;i<mesh.indices.size();i+=3) {
        const auto a=mesh.vertices[mesh.indices[i]].position;
        const auto b=mesh.vertices[mesh.indices[i+1]].position;
        const auto c=mesh.vertices[mesh.indices[i+2]].position;
        if (std::abs(Cross(Sub(b,a),Sub(c,a))[2])<1e-10f) continue;
        const float ab=Cross(Sub(b,a),Sub(p,a))[2];
        const float bc=Cross(Sub(c,b),Sub(p,b))[2];
        const float ca=Cross(Sub(a,c),Sub(p,c))[2];
        if ((ab>=-1e-8f && bc>=-1e-8f && ca>=-1e-8f)
            || (ab<=1e-8f && bc<=1e-8f && ca<=1e-8f)) return true;
    }
    return false;
}
} // namespace

HOLLOW_TEST(StreetSigns_HaveMetricScaleSeparateSteelAndUprightUnmirroredFaces) {
    for (const auto shape:{game::street::SignShape::Octagon,game::street::SignShape::Rectangle}) {
        const auto sign=RequireValue(game::street::MakeRoadSign(shape,.8f,1,2.1f));
        CheckSurface(sign.face);
        CheckSurface(sign.support);
        const auto bounds=ComputeBounds(sign.face.vertices);
        RequireNear(bounds.min.x,-.4f,1e-6,"face half width");
        RequireNear(bounds.max.x,.4f,1e-6,"face half width");
        RequireNear(bounds.min.y,1.6f,1e-6,"face lower edge");
        RequireNear(bounds.max.y,2.6f,1e-6,"face upper edge");
        RequireNear(ComputeBounds(sign.support.vertices).min.y,0,1e-6,"post starts on ground");
        for (const auto& vertex:sign.face.vertices) {
            RequireNear(vertex.normal[2],-1,1e-6,"sign looks toward front -Z");
            RequireNear(vertex.uv[0],vertex.position[0]/.8f+.5f,1e-6,"U left to right");
            RequireNear(vertex.uv[1],.5f-(vertex.position[1]-2.1f),1e-6,"V top to bottom");
            Require(vertex.uv[0]>=0 && vertex.uv[0]<=1 && vertex.uv[1]>=-1e-6f && vertex.uv[1]<=1.000001f,
                "face maps a single complete image");
        }
    }
}

HOLLOW_TEST(StreetStopSign_HasClippedCornersInItsActualGeometry) {
    const auto octagon=RequireValue(game::street::MakeRoadSign(game::street::SignShape::Octagon));
    const auto rectangle=RequireValue(game::street::MakeRoadSign(game::street::SignShape::Rectangle));
    Require(CoversXY(octagon.face,0,2.15f),"stop center is solid");
    Require(CoversXY(octagon.face,0,2.50f),"stop upper center is solid");
    Require(!CoversXY(octagon.face,.35f,2.50f),"stop upper corner is truly cut away");
    Require(CoversXY(rectangle.face,.35f,2.50f),"rectangular signs retain their corners");
    Require(octagon.face.TriangleCount()==8,"octagonal fan has eight real edges");
}

HOLLOW_TEST(StreetPicketFence_HasSeparateChamferedBoardsAndVisibleGaps) {
    const auto fence=RequireValue(game::street::MakePicketFence(4,.95f));
    CheckSurface(fence);
    const auto bounds=ComputeBounds(fence.vertices);
    RequireNear(bounds.min.x,-2,1e-6,"fence starts at requested edge");
    RequireNear(bounds.max.x,2,1e-6,"fence ends at requested edge");
    RequireNear(bounds.min.y,0,1e-6,"posts touch ground");
    RequireNear(bounds.max.y,.95f,1e-6,"post caps use requested height");
    int solid=0,gaps=0;
    for (int i=0;i<400;++i) {
        const float x=-1.8f+static_cast<float>(i)*3.6f/400;
        if (CoversXY(fence,x,.76f)) ++solid;
        else ++gaps;
    }
    Require(solid>100,"individual pickets remain visible");
    Require(gaps>100,"open spaces remain between pickets above rails");
    Require(!CoversXY(fence,-1.99f,.945f),"post corner is chamfered rather than a box");
}

HOLLOW_TEST(StreetRoadRepair_IsDeterministicBoundedAndUsesMetricTopUvs) {
    const auto patch=RequireValue(game::street::MakeRoadRepairPatch(1.4f,5.5f,77));
    const auto repeat=RequireValue(game::street::MakeRoadRepairPatch(1.4f,5.5f,77));
    const auto variant=RequireValue(game::street::MakeRoadRepairPatch(1.4f,5.5f,78));
    CheckSurface(patch);
    const auto bounds=ComputeBounds(patch.vertices);
    RequireNear(bounds.min.x,-.7f,1e-6,"patch width min");
    RequireNear(bounds.max.x,.7f,1e-6,"patch width max");
    RequireNear(bounds.min.z,-2.75f,1e-6,"patch depth min");
    RequireNear(bounds.max.z,2.75f,1e-6,"patch depth max");
    RequireEqual(patch.indices,repeat.indices,"deterministic triangle order");
    bool changed=false;
    for (std::size_t i=0;i<patch.vertices.size();++i) {
        const auto& vertex=patch.vertices[i];
        RequireEqual(vertex.position,repeat.vertices[i].position,"deterministic geometry");
        changed=changed || vertex.position!=variant.vertices[i].position;
        RequireNear(vertex.normal[1],1,1e-6,"repair faces up");
        RequireNear(vertex.position[1],0,1e-6,"repair stays coplanar");
        RequireNear(vertex.uv[0],vertex.position[0],1e-6,"metric U");
        RequireNear(vertex.uv[1],-vertex.position[2],1e-6,"metric V");
    }
    Require(changed,"different seed changes only corner cuts");
}

HOLLOW_TEST(StreetDetails_RejectInvalidAndUnboundedGeometryRequests) {
    constexpr float nan=std::numeric_limits<float>::quiet_NaN();
    constexpr float infinity=std::numeric_limits<float>::infinity();
    for (float value:{nan,infinity,-1.0f,0.0f,10000.0f}) {
        Require(!game::street::MakePicketFence(value),"invalid fence length");
        Require(!game::street::MakePicketFence(3,value),"invalid fence height");
        Require(!game::street::MakeRoadRepairPatch(value,1),"invalid patch width");
        Require(!game::street::MakeRoadRepairPatch(1,value),"invalid patch depth");
        Require(!game::street::MakeRoadSign(game::street::SignShape::Rectangle,value),"invalid sign width");
        Require(!game::street::MakeRoadSign(game::street::SignShape::Rectangle,.75f,value),"invalid sign height");
        Require(!game::street::MakeRoadSign(game::street::SignShape::Rectangle,.75f,.75f,value),"invalid post height");
    }
    Require(!game::street::MakeRoadSign(static_cast<game::street::SignShape>(20)),"unknown sign shape");
    Require(!game::street::MakeRoadSign(game::street::SignShape::Octagon,1,1,.55f),"sign cannot intersect ground");
}

int main(int argc,char** argv) { return RunAll("HollowStreetDetailGeometryTests",argc,argv); }
