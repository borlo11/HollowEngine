#include "Game/ArchitectureGeometry.h"
#include "Game/TownPlan.h"
#include "Game/TownArchitectureMapping.h"
#include "TestSupport.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <string>
#include <string_view>

using namespace hollow;
using namespace hollow::test;
namespace {
using Point=std::array<float,3>;
using Profile=game::architecture::Profile;
using Details=game::architecture::Details;
constexpr std::array<Profile,8> profiles{Profile::PorchHouse,Profile::RanchHouse,Profile::CraftsmanHouse,
    Profile::Retail,Profile::Diner,Profile::Garage,Profile::Municipal,Profile::CommunityHall};
std::array<const MeshData*,6> Buckets(const Details& details) {
    return {&details.trim,&details.timber,&details.masonry,&details.metal,&details.glazing,&details.roof};
}
Point Sub(const Point& a,const Point& b) { return {a[0]-b[0],a[1]-b[1],a[2]-b[2]}; }
Point Cross(const Point& a,const Point& b) {
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
float Dot(const Point& a,const Point& b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
bool Residential(Profile p) {
    return p==Profile::PorchHouse || p==Profile::RanchHouse || p==Profile::CraftsmanHouse;
}
float Highest(const Details& details) {
    float top=-100;
    for (const auto* mesh:Buckets(details))
        for (const auto& vertex:mesh->vertices) top=std::max(top,vertex.position[1]);
    return top;
}
} // namespace

HOLLOW_TEST(ArchitectureProfiles_AreDeterministicValidAndUseFiniteUnitNormals) {
    for (const auto profile:profiles) {
        const auto a=game::architecture::MakeDetails({10,3.6f,9},profile,4).Value();
        const auto b=game::architecture::MakeDetails({10,3.6f,9},profile,4).Value();
        const auto repeated=Buckets(b);
        const auto buckets=Buckets(a);
        std::size_t triangles=0;
        for (std::size_t bucket=0;bucket<buckets.size();++bucket) {
            const auto& mesh=*buckets[bucket];
            const auto& again=*repeated[bucket];
            RequireEqual(mesh.indices,again.indices,"stable topology");
            RequireEqual(mesh.vertices.size(),again.vertices.size(),"stable vertex count");
            if (mesh.indices.empty()) continue;
            RequireOk(ValidateMeshData(mesh));
            triangles+=mesh.TriangleCount();
            for (std::size_t i=0;i<mesh.vertices.size();++i) {
                const auto& vertex=mesh.vertices[i];
                RequireEqual(vertex.position,again.vertices[i].position,"stable position");
                RequireEqual(vertex.normal,again.vertices[i].normal,"stable normal");
                RequireEqual(vertex.uv,again.vertices[i].uv,"stable UV");
                RequireEqual(vertex.color,again.vertices[i].color,"stable tint");
                RequireNear(Dot(vertex.normal,vertex.normal),1,2e-5,"normal has unit length");
            }
            for (std::size_t i=0;i<mesh.indices.size();i+=3) {
                const auto& first=mesh.vertices[mesh.indices[i]];
                const auto& second=mesh.vertices[mesh.indices[i+1]];
                const auto& third=mesh.vertices[mesh.indices[i+2]];
                const Point area=Cross(Sub(second.position,first.position),Sub(third.position,first.position));
                Require(Dot(area,area)>1e-19f,"every architectural triangle has area");
                Require(Dot(area,first.normal)>0,"first normal agrees with winding");
                Require(Dot(area,second.normal)>0,"second normal agrees with winding");
                Require(Dot(area,third.normal)>0,"third normal agrees with winding");
            }
        }
        Require(triangles>300 && triangles<12000,"details remain substantial but suitable for a small-town kit");
    }
}

HOLLOW_TEST(ArchitectureProfiles_KeepTheExistingGroundLevelDoorApproachOpen) {
    // Dimensions cover the smallest supported shell and the largest real civic
    // building. An obstruction in this box would collide with a walking player.
    for (const auto size:{DirectX::XMFLOAT3{8,3.1f,6},DirectX::XMFLOAT3{10,3.6f,9},
            DirectX::XMFLOAT3{14,5,11}}) {
        for (const auto profile:profiles) {
            const auto details=game::architecture::MakeDetails(size,profile,2).Value();
            const float center=Residential(profile)?-.20f*size.x:0;
            const Point corridorLow{center-.625f,.04f,-size.z*.5f-1.75f};
            const Point corridorHigh{center+.625f,2.15f,-size.z*.5f+.025f};
            for (const auto* mesh:Buckets(details)) {
                for (std::size_t i=0;i<mesh->indices.size();i+=3) {
                    Point lo{1000,1000,1000},hi{-1000,-1000,-1000};
                    for (std::size_t corner=0;corner<3;++corner) {
                        const auto& p=mesh->vertices[mesh->indices[i+corner]].position;
                        for (std::size_t axis=0;axis<3;++axis) {
                            lo[axis]=std::min(lo[axis],p[axis]); hi[axis]=std::max(hi[axis],p[axis]);
                        }
                    }
                    bool overlaps=true;
                    for (std::size_t axis=0;axis<3;++axis)
                        overlaps=overlaps && lo[axis]<corridorHigh[axis]-1e-4f && hi[axis]>corridorLow[axis]+1e-4f;
                    Require(!overlaps,"entry has 1.25m width and 2.15m headroom without new stairs or rails");
                }
            }
        }
    }
}

HOLLOW_TEST(ArchitectureProfiles_RealSitesKeepAccessAndEnvelopeClear) {
    std::size_t ordinal=0;
    for (const auto& site:game::town::Buildings()) {
        const auto index=ordinal++;
        const auto mapping=game::town::MapArchitecture(site,index);
        const auto details=game::architecture::MakeDetails(site.size,mapping.profile,mapping.variation).Value();
        const auto profile=mapping.profile;
        const float ridge=site.size.y+game::architecture::RoofRise(site.size,profile);
        for (const auto* mesh:Buckets(details)) for (const auto& v:mesh->vertices) {
            Require(v.position[0]>=-site.size.x*.5f-.50f && v.position[0]<=site.size.x*.5f+.50f,"real-site detail exceeds facade envelope");
            Require(v.position[2]>=-site.size.z*.5f-1.75f && v.position[2]<=site.size.z*.5f+.50f,"real-site detail exceeds garden envelope");
            Require(v.position[1]>=-.055f && v.position[1]<=ridge+2.2f,"real-site detail exceeds height envelope");
        }
        const auto path=game::town::EntrancePath(site);
        const auto inOwnFootprint=[&](float x,float z,float padding) {
            const float dx=x-site.position.x,dz=z-site.position.z;
            const float sine=std::sin(site.yaw),cosine=std::cos(site.yaw);
            const float localX=cosine*dx-sine*dz,localZ=sine*dx+cosine*dz;
            return std::abs(localX)<=site.size.x*.5f+padding
                && std::abs(localZ)<=site.size.z*.5f+padding;
        };
        Require(inOwnFootprint(path.from.x,path.from.z,.08f),"entrance begins at its own TownPlan footprint");
        Require(!game::town::IsBuildingFootprint(path.to.x,path.to.z,.08f),"entrance exits the building footprint");
        // EntrancePath is emitted as a 1.15 m strip.  Test its actual half
        // width against other lots, while deliberately excluding this site's
        // own footprint (the path necessarily starts inside it).
        constexpr float halfPathWidth=.575f;
        const auto hitsOtherFootprint=[&](float x,float z) {
            for (const auto& other:game::town::Buildings()) {
                if (&other==&site) continue;
                const float dx=x-other.position.x,dz=z-other.position.z;
                const float sine=std::sin(other.yaw),cosine=std::cos(other.yaw);
                const float localX=cosine*dx-sine*dz,localZ=sine*dx+cosine*dz;
                if (std::abs(localX)<=other.size.x*.5f+halfPathWidth &&
                    std::abs(localZ)<=other.size.z*.5f+halfPathWidth) return true;
            }
            return false;
        };
        for (int i=1;i<64;++i) {
            const float t=i/64.0f;
            const float x=path.from.x+(path.to.x-path.from.x)*t;
            const float z=path.from.z+(path.to.z-path.from.z)*t;
            Require(!hitsOtherFootprint(x,z),"entrance path clears adjacent building footprints at full width");
        }
    }
}

HOLLOW_TEST(ArchitectureProfiles_AuthoredMainStreetVariationsKeepDistinctDetailBucketsAndAccess) {
    const auto& buildings=game::town::Buildings();
    const auto& store=buildings[0];
    const auto& office=buildings[2];
    const auto storeMapping=game::town::MapArchitecture(store,0);
    const auto officeMapping=game::town::MapArchitecture(office,2);
    RequireEqual(storeMapping.variation,1000u,"General Store keeps authored variation 1000");
    RequireEqual(officeMapping.variation,1002u,"Post Office keeps authored variation 1002");

    const auto storeDetails=game::architecture::MakeDetails(store.size,storeMapping.profile,
        storeMapping.variation).Value();
    const auto officeDetails=game::architecture::MakeDetails(office.size,officeMapping.profile,
        officeMapping.variation).Value();
    // These are observable CPU-side ownership signals: the store canopy is authored
    // in the roof bucket, while the office's plinth/trim remains in its own buckets.
    Require(!storeDetails.roof.indices.empty(),"General Store authored canopy is present in roof details");
    Require(!storeDetails.timber.indices.empty(),"General Store canopy supports are present in timber details");
    Require(!officeDetails.masonry.indices.empty(),"Post Office authored plinth remains in masonry details");
    Require(!officeDetails.trim.indices.empty(),"Post Office authored trim remains in trim details");

    const auto checkAccessAndBounds=[](const auto& site,const auto& details,Profile profile) {
        const float ridge=site.size.y+game::architecture::RoofRise(site.size,profile);
        for (const auto* mesh:Buckets(details)) for (const auto& vertex:mesh->vertices) {
            Require(vertex.position[0]>=-site.size.x*.5f-.50f && vertex.position[0]<=site.size.x*.5f+.50f,
                "authored detail stays within facade bounds");
            Require(vertex.position[2]>=-site.size.z*.5f-1.75f && vertex.position[2]<=site.size.z*.5f+.50f,
                "authored detail stays within front/garden bounds");
            Require(vertex.position[1]>=-.055f && vertex.position[1]<=ridge+2.2f,
                "authored detail stays within height bounds");
        }
        const float corridorLowX=-.625f,corridorHighX=.625f;
        const float corridorLowZ=-site.size.z*.5f-1.75f,corridorHighZ=-site.size.z*.5f+.025f;
        for (const auto* mesh:Buckets(details)) for (std::size_t i=0;i<mesh->indices.size();i+=3) {
            Point lo{1000,1000,1000},hi{-1000,-1000,-1000};
            for (std::size_t corner=0;corner<3;++corner) {
                const auto& p=mesh->vertices[mesh->indices[i+corner]].position;
                for (std::size_t axis=0;axis<3;++axis) { lo[axis]=std::min(lo[axis],p[axis]); hi[axis]=std::max(hi[axis],p[axis]); }
            }
            Require(!(lo[0]<corridorHighX && hi[0]>corridorLowX && lo[1]<2.15f && hi[1]>.04f
                && lo[2]<corridorHighZ && hi[2]>corridorLowZ),"authored front access remains clear");
        }
    };
    checkAccessAndBounds(store,storeDetails,storeMapping.profile);
    checkAccessAndBounds(office,officeDetails,officeMapping.profile);
}

HOLLOW_TEST(ArchitectureProfiles_StayInsideTheirReservedGardenAndRoofEnvelope) {
    for (const auto profile:profiles) {
        for (unsigned variant=0;variant<3;++variant) {
            constexpr DirectX::XMFLOAT3 size{10,3.6f,9};
            const auto details=game::architecture::MakeDetails(size,profile,variant).Value();
            const float ridge=size.y+game::architecture::RoofRise(size,profile);
            for (const auto* mesh:Buckets(details)) {
                for (const auto& vertex:mesh->vertices) {
                    const auto& p=vertex.position;
                    Require(p[0]>=-size.x*.5f-.50f && p[0]<=size.x*.5f+.50f,"eaves and utilities stay beside their own building");
                    Require(p[2]>=-size.z*.5f-1.75f && p[2]<=size.z*.5f+.50f,"front porch fits the existing vegetation reservation");
                    Require(p[1]>=-.055f && p[1]<=ridge+2.2f,"landmark silhouette remains within its declared height envelope");
                }
            }
        }
    }
}

HOLLOW_TEST(ResidentialFrontGardensClearEveryPorchAndStayOnTheFacade) {
    std::size_t ordinal=0,gardens=0;
    for (const auto& site:game::town::Buildings()) {
        const auto index=ordinal++;
        if (site.kind!=game::town::BuildingKind::House || index%2!=0) continue;
        const auto mapping=game::town::MapArchitecture(site,index);
        const auto profile=mapping.profile;
        const auto porch=game::architecture::HousePorchSpan(site.size,profile);
        // Same placement rule as TownScenery: the bed sits just beyond the deck front.
        constexpr float halfWidth=1.3f,halfDepth=.45f;
        const float centerZ=porch.frontZ-.49f;
        Require(centerZ+halfDepth<=porch.frontZ-.03f,
            std::string("raised bed clears the porch deck of ")+std::string(site.name));
        Require(centerZ-halfDepth>=-site.size.z*.5f-2.70f,
            std::string("raised bed stays inside the front garden of ")+std::string(site.name));
        Require(site.size.x*.27f+halfWidth<=site.size.x*.5f-.04f,
            std::string("raised bed stays within the facade of ")+std::string(site.name));
        ++gardens;
    }
    std::size_t expected=0;
    for (std::size_t index=0;index<game::town::Buildings().size();++index)
        if (game::town::Buildings()[index].kind==game::town::BuildingKind::House && index%2==0) ++expected;
    RequireEqual(gardens,expected,"every even-ordinal House has exactly one front garden");
}

HOLLOW_TEST(ArchitectureMaterials_KeepMetricFacadeDensityAndSeparateUsableCivicSilhouettes) {
    const auto details=game::architecture::MakeDetails({12,4.2f,9},Profile::Retail).Value();
    bool checked=false;
    for (const auto* mesh:Buckets(details)) {
        for (std::size_t i=0;i<mesh->indices.size();i+=3) {
            const auto& a=mesh->vertices[mesh->indices[i]];
            if (std::abs(a.normal[2])<.999f) continue;
            const auto& b=mesh->vertices[mesh->indices[i+1]];
            const float dx=b.position[0]-a.position[0],dy=b.position[1]-a.position[1];
            const float du=b.uv[0]-a.uv[0],dv=b.uv[1]-a.uv[1];
            RequireNear(std::hypot(du,dv),std::hypot(dx,dy),2e-5,"facade UV units remain meters before any draw transform");
            checked=true;
        }
    }
    Require(checked,"metric facade surfaces inspected");
    const auto office=game::architecture::MakeDetails({13,4.8f,10},Profile::Municipal).Value();
    const auto hall=game::architecture::MakeDetails({13,4.8f,10},Profile::CommunityHall).Value();
    Require(Highest(hall)>Highest(office)+.15f,"clock hall has its own taller landmark silhouette");
    Require(hall.trim.TriangleCount()!=office.trim.TriangleCount(),"clock and louver landmarks use separate geometry");
}

HOLLOW_TEST(ArchitectureProfiles_RejectUnusableOrNonFiniteShellDimensions) {
    Require(!game::architecture::MakeDetails({7,3.6f,9},Profile::PorchHouse),"undersized doorway rejected");
    Require(!game::architecture::MakeDetails({10,2,9},Profile::Retail),"insufficient headroom rejected");
    Require(!game::architecture::MakeDetails({10,4,std::numeric_limits<float>::quiet_NaN()},Profile::Retail),"nonfinite shell rejected");
    Require(!game::architecture::MakeDetails({10,4,9},static_cast<Profile>(99)),"unknown style rejected");
}

HOLLOW_TEST(ArchitectureProfiles_DistrictVocabularyIsDeterministicAndDistinct) {
    struct AuthoredHouse {
        std::string_view name;
        std::size_t ordinal;
        unsigned district;
        Profile profile;
    };
    // This is an authored catalogue of representative town-plan sites.  It
    // deliberately does not derive districts from coordinates: the test must
    // catch a mapping regression rather than repeat MapArchitecture's rule.
    constexpr std::array<AuthoredHouse,17> authored{{
        {"Maple Street House 1",6,0,Profile::PorchHouse},
        {"Maple Street House 2",7,0,Profile::PorchHouse},
        {"Maple Street House 3",9,0,Profile::PorchHouse},
        {"Riverbend House 1",12,1,Profile::RanchHouse},
        {"Riverbend House 2",13,1,Profile::RanchHouse},
        {"Riverbend House 3",14,1,Profile::RanchHouse},
        {"Riverbend House 4",15,1,Profile::RanchHouse},
        {"Riverbend House 5",16,1,Profile::RanchHouse},
        {"Riverbend House 6",17,1,Profile::RanchHouse},
        {"Riverbend House 7",18,1,Profile::RanchHouse},
        {"Cedar Lane House 1",19,2,Profile::CraftsmanHouse},
        {"Cedar Lane House 2",20,2,Profile::CraftsmanHouse},
        {"Cedar Lane House 3",21,2,Profile::CraftsmanHouse},
        {"Cedar Lane House 4",22,2,Profile::CraftsmanHouse},
        {"Cedar Lane House 5",23,2,Profile::CraftsmanHouse},
        {"Cedar Lane House 6",24,2,Profile::CraftsmanHouse},
        {"Cedar Lane House 7",25,2,Profile::CraftsmanHouse}
    }};
    std::array<bool,3> seen{};
    std::array<bool,3> semanticProfile{};
    std::array<std::size_t,3> signatures{};
    const auto& buildings=game::town::Buildings();
    for (const auto& expected:authored) {
        Require(expected.ordinal<buildings.size(),"authored house ordinal remains in TownPlan");
        const auto& site=buildings[expected.ordinal];
        RequireEqual(std::string_view(site.name),expected.name,"authored house name remains at stable ordinal");
        Require(site.kind==game::town::BuildingKind::House,"authored district case names a house");
        const auto mapping=game::town::MapArchitecture(site,expected.ordinal);
        const auto profile=mapping.profile;
        RequireEqual(profile,expected.profile,"real house maps to its authored district vocabulary");
        semanticProfile[expected.district]=true;
        const auto variation=mapping.variation;
        const auto expectedVariation=expected.district*8u
            + static_cast<unsigned>((expected.ordinal+site.palette)%8u);
        RequireEqual(variation,expectedVariation,"house variation keeps authored district and palette vocabulary");
        const auto d=game::architecture::MakeDetails(site.size,profile,variation).Value();
        std::size_t signature=d.trim.vertices.size()*131+d.roof.vertices.size()*17+d.masonry.indices.size();
        seen[expected.district]=true; signatures[expected.district]^=signature;
    }
    Require(semanticProfile[0]&&semanticProfile[1]&&semanticProfile[2],"all authored districts have their expected house vocabulary");
    Require(seen[0]&&seen[1]&&seen[2],"all authored districts are represented");
    Require(signatures[0]!=signatures[1]&&signatures[1]!=signatures[2]&&signatures[0]!=signatures[2],"district geometry signatures are distinct as a secondary check");
}

int main(int argc,char** argv) { return RunAll("HollowArchitectureGeometryTests",argc,argv); }
