#include "Game/AshValleyGame.h"
#include "Game/RuralGeometry.h"
#include "Game/TownGeometry.h"
#include "Game/TownPlan.h"
#include "Game/TownArchitectureMapping.h"
#include "Game/ArchitectureGeometry.h"
#include "Game/StreetGeometry.h"
#include "Game/NatureGeometry.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace hollow::game {
namespace {
void TownCheck(const Result<void>& result) {
    if (!result) throw std::runtime_error(result.GetError().Describe());
}

// A horizontal strip with repeatable metre-based UVs. Topology is shared for roads,
// footpaths and pavements, while river crossings are left open for the bridges.
void Strip(MeshData& mesh, const town::RoadSegment& road, float width, float offset, float height,
           bool riverGap, bool avoidStreets=false) {
    const float dx=road.to.x-road.from.x,dz=road.to.z-road.from.z;
    const float length=std::hypot(dx,dz);
    if (length<.01f) return;
    const float rightX=dz/length,rightZ=-dx/length;
    const unsigned steps=static_cast<unsigned>(std::ceil(length));
    const auto start=static_cast<std::uint32_t>(mesh.vertices.size());
    for (unsigned step=0;step<=steps;++step) {
        const float t=static_cast<float>(step)/static_cast<float>(steps);
        for (float side : {-1.0f,1.0f}) {
            const float lateral=offset+side*width*.5f;
            const float x=road.from.x+dx*t+rightX*lateral;
            const float z=road.from.z+dz*t+rightZ*lateral;
            mesh.vertices.emplace_back(std::array<float,3>{x,height,z},std::array<float,4>{1,1,1,1},
                std::array<float,2>{x/3.0f,-z/3.0f},std::array<float,3>{0,1,0});
        }
        if (step>0) {
            const float centerZ=road.from.z+dz*(static_cast<float>(step)-.5f)/static_cast<float>(steps);
            if (riverGap && std::abs(centerZ-16.0f)<3.3f) continue;
            const float centerX=road.from.x+dx*(static_cast<float>(step)-.5f)/static_cast<float>(steps);
            if (avoidStreets && town::IsStreet(centerX+rightX*offset,centerZ+rightZ*offset,width*.5f)) continue;
            const auto a=start+(step-1)*2;
            for (auto index : {a,a+2,a+3,a,a+3,a+1}) mesh.indices.push_back(index);
        }
    }
}
}

void AshValleyGame::BuildTown() {
    auto& renderer=application_.Renderer();
    auto& assets=application_.Assets();
    const auto textured=[&](const char* filename, DirectX::XMFLOAT4 tint={1,1,1,1},float strength=.5f) {
        const std::string stem(filename);
        auto color=assets.LoadTexture("Textures/AshValley/"+stem+".png");
        auto normal=assets.LoadTexture("Textures/AshValley/"+stem+"_normal.png",TextureOptions{ColorSpace::Linear,true});
        if (!color) throw std::runtime_error(color.GetError().Describe());
        if (!normal) throw std::runtime_error(normal.GetError().Describe());
        return renderer.CreateMaterial(tint,color.Value(),TextureSampling{},SpecularParams{.1f,24},normal.Value(),strength);
    };
    const auto asphalt=textured("asphalt",{1,1,1,1},.4f);
    const auto concrete=textured("concrete",{1,1,1,1},.45f);
    const auto brick=textured("brick",{1,1,1,1},.6f);
    const auto shingles=textured("roofing_shingles",{1,1,1,1},.45f);
    const auto wood=textured("timber",{1,1,1,1},.5f);
    const auto metal=textured("metal",{.86f,.91f,.92f,1},.4f);
    const auto paintWhite=textured("painted_wood",{.94f,.94f,.85f,1});
    const auto paintBlue=textured("painted_wood",{.59f,.72f,.80f,1});
    const auto paintGreen=textured("painted_wood",{.65f,.74f,.61f,1});
    const auto paintRed=textured("painted_wood",{.78f,.54f,.43f,1});
    const auto paintCream=textured("painted_wood",{.86f,.80f,.64f,1});
    const std::array<MaterialHandle,5> siding{paintWhite,paintBlue,paintGreen,paintCream,paintRed};
    const auto neutral=renderer.CreateMaterial();
    const auto glass=renderer.CreateMaterial({.78f,.86f,.90f,1},{},{},{.25f,80});
    const auto steel=renderer.CreateMaterial({.25f,.29f,.28f,1},{},{},{.4f,55});
    const auto yellow=renderer.CreateMaterial({.86f,.70f,.27f,1});
    const auto white=renderer.CreateMaterial({.84f,.84f,.76f,1});
    const auto shell=town::MakeStorefrontShell();
    const auto panes=renderer.CreateMesh(town::MakeStorefrontGlazing());
    const auto awning=renderer.CreateMesh(town::MakeShopAwning());
    const auto house=rural::MakeCabinShell();
    const auto roof=rural::MakeGabledRoof();
    const auto lamp=renderer.CreateMesh(town::MakeStreetLamp());
    const auto bridge=renderer.CreateMesh(rural::MakeBridgeDeck());
    const auto fence=renderer.CreateMesh(rural::MakeFenceSegment());
    const auto surface=[&](MeshData mesh,DirectX::XMFLOAT3 scale,float tileMetres) {
        TownCheck(town::ApplyMetreUvs(mesh,scale,tileMetres));
        return renderer.CreateMesh(mesh);
    };

    const auto collider=[&](const char* name,DirectX::XMFLOAT3 center,DirectX::XMFLOAT3 half,float yaw=0) {
        EntityDesc description;
        description.name=name;
        description.transform.position=center;
        description.transform.rotation=RotationAroundY(yaw);
        const auto id=scene_.Create(description).Value();
        TownCheck(physics_.AddStaticCollider(id,{{0,0,0},half}));
    };
    const auto localCollider=[&](const town::BuildingSite& site,DirectX::XMFLOAT3 center,DirectX::XMFLOAT3 half) {
        const float sine=std::sin(site.yaw),cosine=std::cos(site.yaw);
        collider("town building wall",{site.position.x+cosine*center.x+sine*center.z,center.y,
            site.position.z-sine*center.x+cosine*center.z},half,site.yaw);
    };
    MeshData roads,pavements,footpaths;
    for (const auto& road : town::Roads()) {
        Strip(roads,road,road.width,0,.032f,true);
        for (float side : {-1.0f,1.0f}) Strip(pavements,road,1.65f,side*(road.width*.5f+.95f),.065f,true,true);
    }
    Place("Ash Valley paved street network",renderer.CreateMesh(roads),asphalt);
    Place("Main Street and neighborhood pavements",renderer.CreateMesh(pavements),concrete);
    const auto kerb=street::MakeKerb(2.0f).Value();
    const auto kerbMesh=renderer.CreateMesh(kerb);
    for (const auto& road:town::Roads()) {
        const float dx=road.to.x-road.from.x,dz=road.to.z-road.from.z;
        const float length=std::hypot(dx,dz),yaw=std::atan2(dx,dz);
        for (float side:{-1.0f,1.0f}) for (float along=0;along+2<=length;along+=2) {
            const float x=road.from.x+dx*(along+1)/length+dz/length*side*(road.width*.5f+.05f);
            const float z=road.from.z+dz*(along+1)/length-dx/length*side*(road.width*.5f+.05f);
            if (std::abs(z-16)<4.3f || town::IsStreet(x,z,.035f)) continue;
            Place("bevelled pavement kerb",kerbMesh,concrete,{x-dx/length,0,z-dz/length},{1,1,1},yaw);
        }
    }
    const auto garden=street::MakeRaisedBed(2.6f,.9f,.45f).Value();
    const auto gardenBorder=renderer.CreateMesh(garden.border),gardenSoil=renderer.CreateMesh(garden.soil);
    const auto soil=textured("trail",{.64f,.58f,.45f,1},.35f);
    const auto gardenFern=renderer.CreateMesh(nature::MakeFern(208));

    std::size_t buildingIndex=0;
    for (const auto& site : town::Buildings()) {
        const auto ordinal=buildingIndex++;
        const bool residential=site.kind==town::BuildingKind::House;
        const auto mapping=town::MapArchitecture(site,ordinal);
        const auto profile=mapping.profile;
        const bool authoredGeneralStore=site.kind==town::BuildingKind::Store && mapping.variation==1000u;
        // The Blender store replaces the whole procedural building (shell, roof, glazing, front
        // details, sign) when it loads and fits its site; otherwise the reason is logged and the
        // procedural facade below is built. Colliders and the entrance path are shared by both.
        const bool useAuthoredGeneralStore=authoredGeneralStore && PlaceAuthoredGeneralStore(ordinal);
        const auto bodyMaterial=residential?siding[site.palette%siding.size()]
            :site.kind==town::BuildingKind::Garage?siding[site.palette%siding.size()]:
            site.kind==town::BuildingKind::Civic?paintCream:site.kind==town::BuildingKind::Diner?paintWhite:brick;
        if (!useAuthoredGeneralStore) {
            const auto body=surface(residential?house:shell,site.size,residential?1.5f:1.0f);
            Place(std::string(site.name),body,bodyMaterial,site.position,site.size,site.yaw);
            const DirectX::XMFLOAT3 roofPosition{site.position.x,site.size.y,site.position.z};
            const DirectX::XMFLOAT3 roofScale{site.size.x+.65f,
                architecture::RoofRise(site.size,profile)/.45f,site.size.z+.65f};
            Place(std::string(site.name)+" roof",surface(roof,roofScale,residential?1.8f:2.4f),
                residential?shingles:metal,roofPosition,roofScale,site.yaw);
            if (!residential) Place(std::string(site.name)+" glazing",panes,glass,site.position,site.size,site.yaw);
        }
        // The authored General Store front owns its canopy in ArchitectureGeometry
        // (variation 1000). Do not add the legacy generic canopy as well: the two
        // surfaces occupy the same entrance frontage and can z-fight. Other retail
        // fronts, including the Post Office (1002), retain the generic treatment.
        if (!residential && site.kind!=town::BuildingKind::Civic && site.kind!=town::BuildingKind::Garage
            && !authoredGeneralStore) {
            const float sine=std::sin(site.yaw),cosine=std::cos(site.yaw);
            const DirectX::XMFLOAT3 canopyPosition{site.position.x+sine*(-site.size.z*.5f-.85f),site.size.y*.69f,
                site.position.z+cosine*(-site.size.z*.5f-.85f)};
            Place(std::string(site.name)+" entrance canopy",awning,neutral,canopyPosition,
                {site.size.x*.94f,1.3f,1.8f},site.yaw);
        }
        const auto variation=mapping.variation;
        auto details=architecture::MakeDetails(site.size,profile,variation);
        if (!details) throw std::runtime_error(details.GetError().Describe());
        const auto detail=[&](const char* label,const MeshData& mesh,MaterialHandle material) {
            if (mesh.indices.empty()) return;
            Place(std::string(site.name)+label,renderer.CreateMesh(mesh),material,site.position,{1,1,1},site.yaw);
        };
        if (!useAuthoredGeneralStore) {
        detail(" painted joinery",details.Value().trim,paintWhite);
        detail(" veranda and structure",details.Value().timber,wood);
        detail(" foundations and chimney",details.Value().masonry,concrete);
        detail(" gutters and utilities",details.Value().metal,steel);
        detail(" deep window panes",details.Value().glazing,glass);
        detail(" porch and dormer roof",details.Value().roof,residential?shingles:metal);
        }
        if (residential && ordinal%2==0) {
            // Wide ranch porches reach most of the facade, so a fixed .27W bed would sit on
            // the deck. Put the bed just beyond the porch front edge, beside the entrance
            // path, instead of trying to squeeze it onto the remaining strip of lawn.
            const auto porch=architecture::HousePorchSpan(site.size,profile);
            const float localX=site.size.x*.27f,localZ=porch.frontZ-.49f;
            const float sine=std::sin(site.yaw),cosine=std::cos(site.yaw);
            const DirectX::XMFLOAT3 bedPosition{site.position.x+cosine*localX+sine*localZ,0,
                site.position.z-sine*localX+cosine*localZ};
            Place("tended raised garden border",gardenBorder,wood,bedPosition,{1,1,1},site.yaw);
            Place("raised garden soil",gardenSoil,soil,bedPosition,{1,1,1},site.yaw);
            localCollider(site,{localX,.225f,localZ},{1.3f,.225f,.45f});
            for (float offset:{-.85f,-.28f,.28f,.85f}) {
                Place("garden fern rosette",gardenFern,neutral,{bedPosition.x+cosine*offset,.39f,
                    bedPosition.z-sine*offset},{.38f,.38f,.38f},site.yaw+offset);
            }
        }
        // Leave the actual model doorway open, and keep the other walls physically solid.
        const float w=site.size.x,d=site.size.z,h=site.size.y;
        localCollider(site,{0,h*.5f,d*.5f-.06f},{w*.5f,h*.5f,.06f});
        for (float side : {-1.0f,1.0f}) localCollider(site,{side*(w*.5f-.06f),h*.5f,0},{.06f,h*.5f,d*.5f});
        const float doorLeft=residential?-.30f*w:-.085f*w;
        const float doorRight=residential?-.10f*w:.085f*w;
        const float doorHeight=(residential?.70f:.72f)*h;
        const float leftWidth=doorLeft+w*.5f,rightWidth=w*.5f-doorRight;
        localCollider(site,{-w*.5f+leftWidth*.5f,h*.5f,-d*.5f+.06f},{leftWidth*.5f,h*.5f,.06f});
        localCollider(site,{doorRight+rightWidth*.5f,h*.5f,-d*.5f+.06f},{rightWidth*.5f,h*.5f,.06f});
        localCollider(site,{(doorLeft+doorRight)*.5f,doorHeight+(h-doorHeight)*.5f,-d*.5f+.06f},
            {(doorRight-doorLeft)*.5f,(h-doorHeight)*.5f,.06f});
        Strip(footpaths,town::EntrancePath(site),1.15f,0,.025f,false);
    }
    Place("front garden paths",renderer.CreateMesh(footpaths),concrete);

    // Two usable road crossings connect the residential banks, alongside the original covered bridge.
    for (float x : {-34.0f,34.0f}) {
        Place("neighborhood road bridge",bridge,wood,{x,.015f,16},{9.4f,1,6.7f});
        collider("road bridge support",{x,-.25f,16},{4.7f,.25f,3.35f});
        for (float side : {-1.0f,1.0f}) {
            Place("bridge guardrail",fence,steel,{x+side*4.7f,0,16},{6.7f,1.0f,1},1.57079633f);
            collider("road bridge rail",{x+side*4.7f,.5f,16},{.1f,.5f,3.35f});
        }
    }
    // Subtle center markings, parking bays and crosswalks make Main Street read as a present-day town.
    for (float x=-52;x<54;x+=6) {
        for (float z : {-14.10f,-13.90f}) Box("Main Street yellow center line",{x,.055f,z},{3.5f,.012f,.075f},yellow,false);
    }
    for (float x=-1.6f;x<1.7f;x+=.65f) Box("Main Street crossing",{x,.06f,-14},{.34f,.012f,6.2f},white,false);
    for (float x=-50;x<54;x+=13) {
        Place("Main Street lamp",lamp,neutral,{x,0,-9.6f});
        collider("lamp pole",{x,2.3f,-9.6f},{.09f,2.3f,.09f});
    }
    for (float z : {31.0f,62.0f,88.0f,109.0f}) {
        for (float x : {-30.2f,30.2f}) Place("neighborhood streetlamp",lamp,neutral,{x,0,z},{1,1,1},x<0?1.57079633f:-1.57079633f);
    }

    constexpr std::array<const char*,5> filenames{"pickup_truck","fuel_pump","bench","trash_bin","diner_sign"};
    for (std::size_t i=0;i<filenames.size();++i) {
        auto loaded=assets.LoadModel(std::string("Models/AshValley/town_props/")+filenames[i]+".obj");
        if (!loaded) throw std::runtime_error(loaded.GetError().Describe());
        townModels_[i]=loaded.Value();
    }
    const auto prop=[&](std::size_t index,DirectX::XMFLOAT3 position,float yaw=0) {
        Transform transform;
        transform.position=position;
        transform.rotation=RotationAroundY(yaw);
        static_cast<void>(scene_.CreateModel(*townModels_[index],transform).Value());
        const auto bounds=townModels_[index]->Bounds();
        const DirectX::XMFLOAT3 localCenter{(bounds.min.x+bounds.max.x)*.5f,(bounds.min.y+bounds.max.y)*.5f,(bounds.min.z+bounds.max.z)*.5f};
        const DirectX::XMFLOAT3 half{(bounds.max.x-bounds.min.x)*.48f,(bounds.max.y-bounds.min.y)*.5f,(bounds.max.z-bounds.min.z)*.48f};
        const float sine=std::sin(yaw),cosine=std::cos(yaw);
        collider("town prop collision",{position.x+cosine*localCenter.x+sine*localCenter.z,position.y+localCenter.y,
            position.z-sine*localCenter.x+cosine*localCenter.z},half,yaw);
    };
    for (float x : {-44.0f,-18.0f,18.0f,43.0f}) prop(0,{x,0,-16.0f},1.57079633f);
    prop(0,{-39,0,72},0);
    prop(0,{39,0,44},3.14159265f);
    prop(1,{40,0,-7.7f});
    prop(1,{46,0,-7.7f});
    prop(4,{-21.5f,0,-9.4f});
    for (float x : {-37.5f,-9.0f,11.0f,51.0f}) {
        prop(2,{x,0,-19.2f},3.14159265f);
        prop(3,{x+1.6f,0,-19.2f});
    }
    prop(2,{-7,0,95});
    prop(2,{7,0,95});
    constexpr std::array<const char*,2> architectureProps{"fire_hydrant","postal_mailbox"};
    for (std::size_t i=0;i<architectureProps.size();++i) {
        const auto model=assets.LoadModel(std::string("Models/AshValley/architecture_props/")+architectureProps[i]+".obj");
        if (!model) throw std::runtime_error(model.GetError().Describe());
        Transform transform;
        transform.position=i==0?DirectX::XMFLOAT3{-39,0,-9.3f}:DirectX::XMFLOAT3{-18,0,-9.4f};
        static_cast<void>(scene_.CreateModel(*model.Value(),transform).Value());
        collider("street service prop",{transform.position.x,i==0?.55f:.72f,transform.position.z},
            {i==0?.30f:.33f,i==0?.55f:.72f,i==0?.29f:.39f});
    }
    for (const auto& span:std::array<std::array<float,2>,2>{{{3,35},{35,62}}}) {
        const auto cable=street::MakeUtilitySpan(span[1]-span[0],8.8f,.7f).Value();
        Place("Route 19 connected overhead service wires",renderer.CreateMesh(cable),steel,{10.5f,0,span[0]},{1.55f,1,1});
    }
    // Facade signs are rendered as original baked lettering, not developer overlays.
    for (std::size_t index=0;index<town::Buildings().size();++index) {
        const auto& site=town::Buildings()[index];
        if (site.kind==town::BuildingKind::House) continue;
        // The authored store paints the same lettering on its own sign board.
        if (generalStore_.mode==GeneralStoreMode::Authored && town::MapArchitecture(site,index).variation==1000u) continue;
        const auto path=std::string("Textures/AshValley/Signs/shop_")+std::to_string(index)+".png";
        const auto sign=assets.LoadTexture(path);
        if (!sign) throw std::runtime_error(sign.GetError().Describe());
        const auto material=renderer.CreateMaterial({1,1,1,1},sign.Value(),TextureSampling{TextureFilter::Anisotropic,TextureAddress::Clamp});
        // The cube's front UV covers the label once; the shallow sides are hidden in the facade.
        const float sine=std::sin(site.yaw),cosine=std::cos(site.yaw);
        Place(std::string(site.name)+" sign",cube_,material,
            {site.position.x+sine*(-site.size.z*.5f-.05f),site.size.y*.87f,
             site.position.z+cosine*(-site.size.z*.5f-.05f)},
            {site.size.x*.78f/1.5f,.65f/1.5f,.045f/1.5f},site.yaw);
    }
}

} // namespace hollow::game
