#pragma once

#include "Engine/Assets/MeshData.h"
#include "Engine/Core/Application.h"
#include "Engine/Core/InputActions.h"
#include "Engine/Renderer/RenderQueue.h"
#include "Engine/World/Camera.h"
#include "Game/AshValleyWorld.h"
#include "Game/PlayerController.h"
#include "Game/VisualSettings.h"

#include <array>
#include <filesystem>
#include <string>

namespace hollow::game {

struct ValleyInput {
    float forward = 0.0f;
    float right = 0.0f;
    float mouseX = 0.0f;
    float mouseY = 0.0f;
    bool jump = false;
    bool interact = false;
    bool save = false;
    bool load = false;
    bool cycleLighting = false;
    bool cycleQuality = false;
};

struct EnvironmentSubmissionStats {
    std::array<std::size_t,3> lodItems{};
    std::size_t distanceRejected=0, densityRejected=0;
};

// Content switches for offline visual QA only. The shipped executables never set them: the
// defaults are the production content. They exist so that an authored asset can be compared
// with what it replaces from the same camera, time and lighting, inside one build.
struct ContentOptions {
    bool forceProceduralGeneralStore = false; // draw the procedural facade instead of the Blender store
    bool disableForestPilot = false;          // keep the procedural trees inside the authored test grove
    bool enableExternalMaplePilot = false;    // opt-in external Maple pilot; never changes the authored forest default
    bool disableProfessionalNature = false;   // procedural ferns, no Poly Haven boulders or leaf litter
    bool enableProfessionalNature = false;    // explicit offline QA opt-in; never production default
    bool enableProfessionalTerrain = false;   // bounded forest-floor PBR pilot; never production default
    bool enableProfessionalWater = false;     // opt-in water breakup QA pilot; never production default
};

// Poly Haven nature set (CC0): Fern 02 replaces the procedural fern mesh of the planned ground
// cover, Rock Moss Set 01 boulders sit on Hollow Creek's banks and the grove floor, and Leaves
// Forest Ground litter covers woodland floors (Game/NatureDetailPlan.h). Fallback is not silent:
// the reason is logged and kept here; the procedural ferns are then used and nothing is added.
enum class ProfessionalNatureMode { Disabled, Authored, Fallback };
struct ProfessionalNatureStatus {
    ProfessionalNatureMode mode = ProfessionalNatureMode::Disabled;
    std::string reason;
    std::size_t ferns = 0;          // planned fern placements drawn with Fern 02
    std::size_t rocks = 0;
    std::size_t rockColliders = 0;  // boulders inside the playable valley
    std::size_t skippedGroundCover = 0; // planned plants that would grow through a boulder
    std::size_t floorTiles = 0, floorTriangles = 0;
    std::size_t distantClusters = 0;       // bounded panorama replacements
    std::size_t distantClusterBudget = 24; // QA contract; fallback masses remain untouched
};

// Opt-in External Maple pilot. Authored only when both converted variants (each with three LODs
// and the GLB texture set) loaded; otherwise Fallback, with the reason logged: the grove maples
// then keep the internal ForestPilot model (or the procedural tree if that is unavailable too).
enum class ExternalMaplePilotMode { Disabled, Authored, Fallback };
struct ExternalMaplePilotStatus {
    ExternalMaplePilotMode mode = ExternalMaplePilotMode::Disabled;
    std::string source;
    std::string reason;
    std::size_t replacedTrees = 0;   // grove maples drawn with an external variant
    std::size_t variantsLoaded = 0;  // 0..2 (maple_a, maple_b)
    std::size_t lodsLoaded = 0;      // LOD meshes of the loaded variants, 3 per variant
};

// Which General Store the town actually contains. Fallback is not silent: the reason is logged
// as a warning and kept here for tests and the visual audit.
enum class GeneralStoreMode { Authored, ProceduralFallback };
struct GeneralStoreStatus {
    GeneralStoreMode mode = GeneralStoreMode::ProceduralFallback;
    std::string source;      // asset path that was attempted
    std::string reason;      // why the fallback is in use (empty when authored)
    std::size_t parts = 0, triangles = 0;
    MeshBounds bounds;       // engine-space model bounds when loaded
};

// The authored forest pilot: Blender trees that replace the procedural meshes of a few planned
// trees inside one grove, at the planned position, height, yaw and collider.
struct ForestPilotStatus {
    std::size_t replacedTrees = 0;
    std::size_t candidateTrees = 0;   // planned oak/maple/beech trees inside the grove radius
    std::size_t variantsLoaded = 0;
    std::string reason;               // empty when the pilot is active
};

// The playable blockout uses the engine's real scene, physics and renderer. HollowGame remains
// the separate renderer/physics demonstration.
class AshValleyGame final {
public:
    AshValleyGame(Logger& logger, Application& application, std::filesystem::path savePath,
        VisualQuality quality=VisualQuality::High,LightingPreset lighting=LightingPreset::GoldenHour,
        ContentOptions content={});
    void Update(double deltaSeconds);
    void Tick(double deltaSeconds, const ValleyInput& input);
    [[nodiscard]] FrameView PrepareFrame();
    [[nodiscard]] const ashvalley::ValleyState& State() const noexcept { return world_.State(); }
    [[nodiscard]] const Camera& ViewCamera() const noexcept { return camera_; }
    [[nodiscard]] const std::string& Status() const noexcept { return status_; }
    [[nodiscard]] Result<void> SaveGame();
    [[nodiscard]] Result<void> LoadGame();
    void SetVisualQuality(VisualQuality quality);
    void SetLightingPreset(LightingPreset lighting);
    [[nodiscard]] VisualQuality Quality() const noexcept { return quality_; }
    [[nodiscard]] LightingPreset Lighting() const noexcept { return lightingPreset_; }
    [[nodiscard]] const EnvironmentSubmissionStats& EnvironmentStats() const noexcept { return environmentStats_; }
    [[nodiscard]] const GeneralStoreStatus& GeneralStore() const noexcept { return generalStore_; }
    [[nodiscard]] const ForestPilotStatus& ForestPilot() const noexcept { return forestPilot_; }
    [[nodiscard]] const ExternalMaplePilotStatus& ExternalMaplePilot() const noexcept { return externalMaplePilot_; }
    [[nodiscard]] const ProfessionalNatureStatus& ProfessionalNature() const noexcept { return professionalNature_; }

private:
    friend struct AshValleyVisualAccess; // offline capture/benchmark tool, absent from player controls
    struct LodInstance {
        std::array<MeshHandle,3> meshes;
        std::array<MaterialHandle,3> materials;
        DirectX::XMFLOAT4X4 world;
        DirectX::XMFLOAT3 center;
        unsigned previousLevel=3;
        unsigned layer=0; // 0 tree, 1 ground cover, 2 remote woodland mass
        float density=0;
    };
    void AddEnvironmentLod(std::array<MeshHandle,3> meshes,std::array<MaterialHandle,3> materials,
        DirectX::XMFLOAT3 position,DirectX::XMFLOAT3 scale,float yaw,unsigned layer=0,float density=0,
        float sourceHeight=1.0f);
    void BuildNature();
    EntityId Box(std::string name, DirectX::XMFLOAT3 position, DirectX::XMFLOAT3 size,
                 MaterialHandle material, bool solid = true);
    EntityId Place(std::string name, MeshHandle mesh, MaterialHandle material,
                   DirectX::XMFLOAT3 position = {}, DirectX::XMFLOAT3 scale = {1, 1, 1}, float yaw = 0);
    void BuildValley();
    void BuildTown();
    void BuildTownDetails();
    // Loads, validates and places the Blender General Store at its plan site; returns false (and
    // records the reason in generalStore_) when the procedural facade must be used instead.
    bool PlaceAuthoredGeneralStore(std::size_t siteIndex);
    // Forest pilot: [oak, maple, beech][silhouette] with three LODs of bark and foliage meshes in
    // the model's space (root at the origin, height = authored metres). height 0 = not available.
    struct AuthoredTreeLods {
        std::array<MeshHandle,3> bark{}, foliage{};
        std::array<MaterialHandle,3> barkMaterials{}, foliageMaterials{};
        float height=0;
        bool external=false; // External Maple pilot variant (opt-in), not the in-house ForestPilot model
    };
    using AuthoredTreeLibrary=std::array<std::array<AuthoredTreeLods,2>,3>;
    [[nodiscard]] AuthoredTreeLibrary LoadForestPilotLibrary();
    // Replaces the maple silhouettes whose converted External Maple variant fully loaded;
    // records counts and the reason for anything missing in externalMaplePilot_.
    void LoadExternalMaple(std::array<AuthoredTreeLods,2>& maples);
    // Poly Haven nature set: four Fern 02 plants and six Rock Moss Set 01 boulders with three
    // LODs each (authored origin = ground contact), plus the leaf-litter material. loaded is false
    // (and professionalNature_.reason says why) unless every model and texture loaded.
    struct ProfessionalNatureLibrary {
        std::array<std::array<MeshHandle,3>,4> ferns{};
        std::array<float,4> fernHeights{};
        std::array<std::array<MeshHandle,3>,6> rocks{};
        std::array<MeshBounds,6> rockBounds{};
        MaterialHandle fern, rock, litter;
        bool loaded=false;
    };
    [[nodiscard]] ProfessionalNatureLibrary LoadProfessionalNature();
    void SyncState();
    void RefreshPresentation();

    Logger& logger_;
    Application& application_;
    Scene scene_{256};
    PhysicsWorld physics_{scene_};
    PlayerController player_{scene_, physics_};
    ashvalley::ValleyWorld world_;
    Camera camera_;
    InputActionMap actions_;
    RenderQueue queue_;
    MeshHandle cube_;
    ModelHandle noticeboard_;
    std::array<ModelHandle, 5> townModels_{};
    std::array<EntityId, 5> markers_{};
    FrameMatrices frame_;
    FrameLighting lighting_;
    VisualQuality quality_=VisualQuality::High;
    LightingPreset lightingPreset_=LightingPreset::GoldenHour;
    std::vector<LodInstance> environment_;
    std::vector<RenderItem> preparedItems_;
    EnvironmentSubmissionStats environmentStats_;
    ContentOptions content_;
    GeneralStoreStatus generalStore_;
    ForestPilotStatus forestPilot_;
    ExternalMaplePilotStatus externalMaplePilot_;
    ProfessionalNatureStatus professionalNature_;
    double visualTime_=0;
    std::filesystem::path savePath_;
    std::string status_;
    std::string notice_;
    double noticeSeconds_ = 0.0;
    double interpolationAlpha_ = 0.0;
};

} // namespace hollow::game
