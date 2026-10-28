// Offline production-renderer contact sheets: one isolated tree per full-resolution capture.
#include "AshValleyVisualAccess.h"
#include "RendererTestAccess.h"
#include "TestFiles.h"
#include "TestSupport.h"
#include "Engine/Core/Logger.h"
#include "Game/NatureGeometry.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string_view>
using namespace hollow;
using namespace hollow::game;
using namespace hollow::test;
namespace {
bool CheckDebug(D3D11Renderer& renderer, std::ostream& log, const std::string& stage) {
    bool available=false;
    const auto messages=RendererTestAccess::TakeDebugMessages(renderer,available);
    log << stage << ": D3D11 debug layer " << (available?"available":"unavailable")
        << "; warning/error count " << messages.size() << '\n';
    for(const auto& message:messages) log << message << '\n';
    log.flush();
    if(!messages.empty()) throw std::runtime_error("D3D11 diagnostic during "+stage+": "+messages.front());
    return available;
}
void WritePpm(const CapturedFrame& frame,const std::filesystem::path& file) {
    Require(frame.width==1920 && frame.height==1080,"capture must actually be 1920x1080");
    std::ofstream stream(file,std::ios::binary|std::ios::trunc);
    stream << "P6\n" << frame.width << ' ' << frame.height << "\n255\n";
    for(std::size_t i=0;i<frame.rgba.size();i+=4) stream.write(reinterpret_cast<const char*>(frame.rgba.data()+i),3);
    stream.close();
    if(!stream) throw std::runtime_error("Cannot write "+file.string());
}
}
int main(int argc,char** argv) {
    try {
        bool legacy=false;
        bool externalMaple=false; // maple sheets show the opt-in External Maple pilot variants
        std::filesystem::path output="build/authored-asset-audit";
        for(int i=1;i<argc;++i) {
            const std::string_view arg=argv[i];
            if(arg=="--legacy") legacy=true;
            else if(arg=="--external-maple") externalMaple=true;
            else if(arg=="--output" && i+1<argc) output=argv[++i];
            else throw std::invalid_argument("Expected --output PATH, --legacy or --external-maple; got "+std::string(arg));
        }
        if(legacy && externalMaple) throw std::invalid_argument("--legacy and --external-maple are exclusive");
        output=std::filesystem::absolute(output);
        std::filesystem::create_directories(output);
        std::ofstream log(output/"audit.log");
        if(!log) throw std::runtime_error("Cannot create audit log");
        Logger logger(log);
        TempDirectory temporary;
        RuntimeConfig config;config.width=1920;config.height=1080;config.vsync=false;
        Application app(logger,config);
        AshValleyGame game(logger,app,temporary.Path()/"isolated-audit.avs",VisualQuality::High,LightingPreset::GoldenHour,{legacy,legacy,externalMaple});
        auto& renderer=app.Renderer();
        renderer.SetFrustumCullingEnabled(true);
        const auto texture=[&](const std::string& path,ColorSpace color=ColorSpace::Srgb) {
            return RequireValue(app.Assets().LoadTexture("Textures/AshValley/"+path,TextureOptions{color,true}));
        };
        // The game world stays intact; captures submit only the common ground and explicit tree parts.
        MeshData plane;
        plane.vertices={
            {{-70,0,-70},{1,1,1,1},{0,0},{0,1,0}},{{-70,0,70},{1,1,1,1},{0,35},{0,1,0}},
            {{70,0,70},{1,1,1,1},{35,35},{0,1,0}},{{70,0,-70},{1,1,1,1},{35,0},{0,1,0}}};
        plane.indices={0,1,2,0,2,3};
        RenderItem ground;
        ground.mesh=renderer.CreateMesh(plane);
        ground.material=renderer.CreateMaterial({1,1,1,1},texture("ground.png"));
        const auto bark=renderer.CreateMaterial({1,1,1,1},texture("bark.png"),{},{},texture("bark_normal.png",ColorSpace::Linear),.38f);
        auto library=legacy?decltype(AshValleyVisualAccess::LoadForestPreview(game)){}:AshValleyVisualAccess::LoadForestPreview(game);
        if(!legacy) {
            Require(game.ForestPilot().reason.empty(),"authored preview must have no missing assets");
            if(externalMaple) {
                Require(game.ExternalMaplePilot().reason.empty() && game.ExternalMaplePilot().variantsLoaded==2,
                    "External Maple preview must load both converted variants: "+game.ExternalMaplePilot().reason);
                for(const auto& tree:library[1]) Require(tree.external,"maple sheets must show the External Maple variants");
            }
            for(const auto& species:library) for(const auto& tree:species) {
                Require(tree.height>1,"every authored silhouette must load");
                for(unsigned lod=0;lod<3;++lod) {
                    Require(bool(tree.foliage[lod]) && bool(tree.foliageMaterials[lod]),"authored foliage LOD must exist");
                    if(lod<2) Require(bool(tree.bark[lod]) && bool(tree.barkMaterials[lod]),"authored bark LOD must exist");
                }
            }
        }
        FrameMatrices frame;
        DirectX::XMStoreFloat4x4(&frame.view,DirectX::XMMatrixLookAtLH(DirectX::XMVectorSet(0,6,-22,1),DirectX::XMVectorSet(0,7.5f,0,1),DirectX::XMVectorSet(0,1,0,0)));
        DirectX::XMStoreFloat4x4(&frame.projection,DirectX::XMMatrixPerspectiveFovLH(DirectX::XM_PI/3,16.f/9,.1f,1100));
        auto lighting=EnvironmentLighting(LightingPreset::GoldenHour,VisualQuality::High);lighting.timeSeconds=5;
        CheckDebug(renderer,log,"initialization");
        std::ofstream csv(output/"captures.csv");
        if(!csv) throw std::runtime_error("Cannot create capture metadata");
        csv << "file,species,variant,lod,width,height,eye_x,eye_y,eye_z,target_x,target_y,target_z,time,preset,mode,tree_height,fov,aspect,near,far,triangles,color_draws,shadow_draws,shadow_triangles,visible,debug_layer\n" << std::setprecision(9);
        const std::array<std::string,3> names{"oak","maple","beech"};
        for(unsigned species=0;species<3;++species) {
            SurfaceSettings cutout;cutout.alphaCutoff=.36f;cutout.twoSided=true;cutout.responseMode=2;cutout.responseStrength=.35f;
            const auto nearLeaves=renderer.CreateMaterial({1,1,1,1},texture("Foliage/"+names[species]+".png"),{},{},{},1,cutout);
            const auto farLeaves=renderer.CreateMaterial(species==1?DirectX::XMFLOAT4{.55f,.58f,.39f,1}:DirectX::XMFLOAT4{.49f,.56f,.40f,1});
            for(unsigned variant=0;variant<2;++variant) for(unsigned lod=0;lod<3;++lod) {
                SDL_Event event{};
                while(SDL_PollEvent(&event)) if(event.type==SDL_EVENT_QUIT || event.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED) throw std::runtime_error("Audit window closed");
                RenderItem trunk,leaves;
                float scale=15;
                if(legacy) {
                    trunk.mesh=renderer.CreateMesh(nature::MakeTreeTrunk(static_cast<nature::TreeSpecies>(species),static_cast<nature::VegetationLod>(lod),1000+variant*197));
                    leaves.mesh=renderer.CreateMesh(nature::MakeTreeFoliage(static_cast<nature::TreeSpecies>(species),static_cast<nature::VegetationLod>(lod),2000+variant*257));
                    trunk.material=bark;leaves.material=lod==0?nearLeaves:farLeaves;
                } else {
                    const auto& tree=library[species][variant];scale=15/tree.height;
                    trunk.mesh=tree.bark[lod];trunk.material=tree.barkMaterials[lod];
                    leaves.mesh=tree.foliage[lod];leaves.material=tree.foliageMaterials[lod];
                }
                DirectX::XMStoreFloat4x4(&trunk.world,DirectX::XMMatrixScaling(scale,scale,scale));leaves.world=trunk.world;
                std::vector<RenderItem> items{ground};if(trunk.mesh) items.push_back(trunk);items.push_back(leaves);
                const std::string filename=names[species]+"_"+(variant==0?"a":"b")+"_lod"+std::to_string(lod)
                    +(legacy?"_before.ppm":externalMaple&&species==1?"_external.ppm":"_after.ppm");
                const auto captured=RendererTestAccess::Capture(renderer,{.18f,.28f,.38f,1},items,frame,lighting);
                const auto stats=renderer.Stats();
                const bool debug=CheckDebug(renderer,log,filename);
                WritePpm(captured,output/filename);
                csv << filename << ',' << names[species] << ',' << (variant==0?"a":"b") << ',' << lod << ',' << captured.width << ',' << captured.height
                    << ",0,6,-22,0,7.5,0,5,GoldenHour," << (legacy?"procedural":"authored") << ",15," << DirectX::XM_PI/3 << ',' << 16.f/9 << ",0.1,1100,"
                    << stats.colorTriangles << ',' << stats.colorDrawCalls << ',' << stats.shadowDrawCalls << ',' << stats.shadowTriangles << ',' << stats.visibleItems << ',' << (debug?"available":"unavailable") << '\n';
                csv.flush();if(!csv) throw std::runtime_error("Cannot write capture metadata");
                std::cout << filename << '\n';
            }
        }
        return 0;
    } catch(const std::exception& error) {std::cerr << "Authored asset audit failed: " << error.what() << '\n';return 1;}
}
