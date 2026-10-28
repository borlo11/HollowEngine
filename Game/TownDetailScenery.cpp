#include "Game/AshValleyGame.h"
#include "Game/NeighborhoodGeometry.h"
#include "Game/StreetDetailGeometry.h"
#include "Game/TownDetailPlan.h"
#include "Game/TownPlan.h"
#include "Game/NatureGeometry.h"

#include <cmath>
#include <stdexcept>

namespace hollow::game {
namespace {
DirectX::XMFLOAT3 At(const town::BuildingSite& site, DirectX::XMFLOAT3 local) {
    const float s=std::sin(site.yaw),c=std::cos(site.yaw);
    return {site.position.x+c*local.x+s*local.z,site.position.y+local.y,
        site.position.z-s*local.x+c*local.z};
}
MeshData Apron(const town::RoadSegment& path,float width) {
    const float dx=path.to.x-path.from.x,dz=path.to.z-path.from.z,len=std::hypot(dx,dz);
    MeshData mesh;
    if (len<.01f) return mesh;
    for (const auto p:{path.from,path.to}) for (const float sign:{-1.0f,1.0f}) {
        const float x=p.x+sign*dz/len*width*.5f,z=p.z-sign*dx/len*width*.5f;
        mesh.vertices.emplace_back(std::array<float,3>{x,.028f,z},std::array<float,4>{1,1,1,1},
            std::array<float,2>{x/2,-z/2},std::array<float,3>{0,1,0});
    }
    mesh.indices={0,2,3,0,3,1};
    return mesh;
}
}

void AshValleyGame::BuildTownDetails() {
    auto& renderer=application_.Renderer();
    auto& assets=application_.Assets();
    const auto texture=[&](const std::string& path,ColorSpace space=ColorSpace::Srgb) {
        auto loaded=assets.LoadTexture("Textures/AshValley/"+path+".png",TextureOptions{space,true});
        if (!loaded) throw std::runtime_error(loaded.GetError().Describe());
        return loaded.Value();
    };
    const auto textured=[&](const char* name,DirectX::XMFLOAT4 tint,SpecularParams spec=SpecularParams{.04f,18}) {
        return renderer.CreateMaterial(tint,texture(name),{},spec,texture(std::string(name)+"_normal",ColorSpace::Linear),.4f);
    };
    const auto trim=textured("painted_wood",{.88f,.88f,.79f,1});
    const auto roof=textured("roofing_shingles",{.90f,.92f,.92f,1});
    const auto foundation=textured("concrete",{.84f,.83f,.77f,1});
    const auto metal=renderer.CreateMaterial({.34f,.38f,.37f,1},{},{},{.22f,35});
    const auto glazing=renderer.CreateMaterial({.54f,.66f,.68f,1},{},{},{.24f,75});
    const std::array<DirectX::XMFLOAT4,5> colors{{{.94f,.94f,.85f,1},{.59f,.72f,.80f,1},
        {.65f,.74f,.61f,1},{.86f,.80f,.64f,1},{.78f,.54f,.43f,1}}};
    std::array<MaterialHandle,5> siding;
    for (std::size_t i=0;i<siding.size();++i) siding[i]=textured("painted_wood",colors[i]);
    const auto collider=[&](const char* name,DirectX::XMFLOAT3 position,DirectX::XMFLOAT3 half,float yaw=0) {
        EntityDesc desc;
        desc.name=name;
        desc.transform.position=position;
        desc.transform.rotation=RotationAroundY(yaw);
        const auto id=scene_.Create(desc).Value();
        const auto result=physics_.AddStaticCollider(id,{{0,0,0},half});
        if (!result) throw std::runtime_error(result.GetError().Describe());
    };
    for (const auto& addition:town_detail::Annexes()) {
        const auto& site=town::Buildings()[addition.buildingIndex];
        const auto result=neighborhood::MakeSideAnnex(site.size,addition.variant);
        if (!result) throw std::runtime_error(result.GetError().Describe());
        const auto& wing=result.Value();
        const auto part=[&](const MeshData& mesh,MaterialHandle material,const char* label) {
            if (!mesh.indices.empty()) Place(std::string(site.name)+label,renderer.CreateMesh(mesh),material,site.position,{1,1,1},site.yaw);
        };
        part(wing.timber,siding[site.palette%siding.size()]," clapboard side wing");
        part(wing.trim,trim," side wing joinery");
        part(wing.roof,roof," side wing roof");
        part(wing.glazing,glazing," recessed side wing panes");
        part(wing.masonry,foundation," side wing plinth");
        part(wing.metal,metal," side wing gutters");
        const auto& b=wing.solidBounds;
        collider("closed residential side wing",At(site,{(b.min.x+b.max.x)*.5f,(b.min.y+b.max.y)*.5f,(b.min.z+b.max.z)*.5f}),
            {(b.max.x-b.min.x)*.5f,(b.max.y-b.min.y)*.5f,(b.max.z-b.min.z)*.5f},site.yaw);
    }
    for (const auto& sign:town_detail::Signs()) {
        const auto mesh=street::MakeRoadSign(sign.octagon?street::SignShape::Octagon:street::SignShape::Rectangle,
            sign.width,sign.height,sign.centreHeight).Value();
        const auto material=renderer.CreateMaterial({1,1,1,1},texture(std::string("Streetscape/")+sign.texture),
            TextureSampling{TextureFilter::Anisotropic,TextureAddress::Clamp},{.04f,18});
        Place(std::string(sign.texture)+" road sign",renderer.CreateMesh(mesh.face),material,sign.position,{1,1,1},sign.yaw);
        Place("galvanized road sign post",renderer.CreateMesh(mesh.support),metal,sign.position,{1,1,1},sign.yaw);
        const float poleHeight=sign.centreHeight+sign.height*.27f;
        collider("road sign pole",{sign.position.x+std::sin(sign.yaw)*.07f,poleHeight*.5f,
            sign.position.z+std::cos(sign.yaw)*.07f},{.055f,poleHeight*.5f,.055f});
    }
    const auto patchMaterial=textured("asphalt",{.73f,.75f,.72f,1},{.015f,12});
    for (const auto& patch:town_detail::Repairs()) {
        Place("utility trench asphalt repair",renderer.CreateMesh(street::MakeRoadRepairPatch(patch.width,patch.depth,patch.seed).Value()),
            patchMaterial,{patch.position.x,.046f,patch.position.z},{1,1,1},patch.yaw);
    }
    const auto grass=renderer.CreateMesh(nature::MakeGrassClump(1081));
    const auto plain=renderer.CreateMaterial();
    std::size_t plant=0;
    for (const auto& fence:town_detail::Fences()) {
        Place("weathered side garden pickets",renderer.CreateMesh(street::MakePicketFence(fence.length,.90f).Value()),
            trim,fence.position,{1,1,1},fence.yaw);
        collider("garden picket fence",{fence.position.x,.45f,fence.position.z},{fence.length*.5f,.45f,.065f},fence.yaw);
        // Small irregular clumps at the fence feet, away from all pedestrian approaches.
        for (int i=0;i<7;++i) {
            const float along=(static_cast<float>(i)/6-.5f)*(fence.length-.35f);
            const float side=.18f+.07f*static_cast<float>(i%3);
            const float s=std::sin(fence.yaw),c=std::cos(fence.yaw);
            const DirectX::XMFLOAT3 position{fence.position.x+c*along+s*side,.005f,fence.position.z-s*along+c*side};
            const float scale=.32f+.07f*static_cast<float>(i%3);
            AddEnvironmentLod({grass,grass,grass},{plain,plain,plain},position,{scale,scale*.7f,scale},along,1,
                static_cast<float>((++plant*31)%100)/100);
        }
    }
    const auto gravel=textured("stone",{.73f,.72f,.64f,1},{.02f,12});
    for (const std::size_t index:{13u,15u,17u,19u,21u,23u,25u}) {
        const auto& site=town::Buildings()[index];
        // These odd-numbered parcels have no raised bed. Start beyond the porch,
        // alongside the existing door path; do not pave through a veranda or garden.
        auto proxy=site;
        proxy.position=At(site,{site.size.x*.48f,0,-2.35f});
        const auto driveway=town::EntrancePath(proxy);
        auto mesh=Apron(driveway,2.2f);
        if (!mesh.indices.empty()) Place("residential gravel parking apron",renderer.CreateMesh(mesh),gravel);
    }
    struct WindowDisplay {std::size_t building;float side;const char* texture;};
    for (const auto& display:std::array<WindowDisplay,3>{{{0,-1,"window_hardware"},{1,1,"window_coffee"},{2,-1,"window_post_office"}}}) {
        const auto& site=town::Buildings()[display.building];
        // The authored General Store shows real shelves and goods behind its glass instead.
        if (display.building==0 && generalStore_.mode==GeneralStoreMode::Authored) continue;
        const auto material=renderer.CreateMaterial({1,1,1,1},texture(std::string("Streetscape/")+display.texture),
            TextureSampling{TextureFilter::Anisotropic,TextureAddress::Clamp},{.015f,14});
        // Keep the original 1.6 aspect and fit inside the middle lower pane,
        // clear of both vertical mullions and the existing horizontal rail.
        const float width=site.size.x*.1f-.12f,height=width/1.6f;
        const auto panel=MakeBoxMeshData({-width*.5f,-height*.5f,-.014f},{width*.5f,height*.5f,.014f}).Value();
        Place("original shop window display",renderer.CreateMesh(panel),material,
            At(site,{display.side*.28f*site.size.x,site.size.y*.37f,-site.size.z*.5f-.025f}),{1,1,1},site.yaw);
    }
    // Reuse the real Blender frame and roof. Its ranger-specific raised letters
    // and dividers are omitted; a map of the actual street plan fills the board.
    const auto mapPosition=town_detail::kTownMapPosition;
    for (const auto& part:noticeboard_->Parts()) {
        if (part.name.find("raised_")!=std::string::npos || part.name.find("cream_divider")!=std::string::npos) continue;
        Place("town map "+part.name,part.mesh,part.material,mapPosition);
    }
    const auto mapMaterial=renderer.CreateMaterial({1,1,1,1},texture("Streetscape/town_map"),
        TextureSampling{TextureFilter::Anisotropic,TextureAddress::Clamp},{.015f,14});
    const auto mapPanel=renderer.CreateMesh(MakeBoxMeshData({-.945f,.985f,-.121f},{.945f,2.335f,-.107f}).Value());
    Place("Ash Valley street map",mapPanel,mapMaterial,mapPosition);
    for (const float side:{-1.0f,1.0f}) collider("town map timber post",{mapPosition.x+side*1.08f,1.3f,mapPosition.z+.04f},{.08f,1.3f,.09f});
    collider("town map board",{mapPosition.x,1.66f,mapPosition.z},{1.22f,.73f,.08f});
}

} // namespace hollow::game
