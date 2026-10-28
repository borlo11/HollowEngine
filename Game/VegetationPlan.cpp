#include "Game/VegetationPlan.h"

#include "Game/TownPlan.h"
#include "Game/ValleyLandscape.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace hollow::game::vegetation {
namespace {
class Random {
public:
    explicit Random(std::uint32_t seed):state_(seed) {}
    float Unit() { state_=state_*1664525u+1013904223u;return static_cast<float>(state_>>8)/16777216.0f; }
    float Range(float lo,float hi) { return lo+(hi-lo)*Unit(); }
private:
    std::uint32_t state_;
};

bool InTown(float x,float z) {
    const auto b=town::kPlayableArea;
    return x>=b.minX && x<=b.maxX && z>=b.minZ && z<=b.maxZ;
}

float GroveField(float x,float z) {
    // Deliberate green corridors tie the bridges, northern green and hillside woodland
    // together, while large lawns around the civic buildings stay comparatively open.
    constexpr std::array<std::array<float,3>,8> groves{{{-52,12,15},{-15,12,10},{16,13,9},{53,12,15},
        {-9,58,10},{14,84,12},{-51,113,15},{52,113,15}}};
    float density=0;
    for (const auto& grove:groves) {
        const float distance=std::hypot(x-grove[0],z-grove[1]);
        density=std::max(density,std::clamp(1-distance/grove[2],0.0f,1.0f));
    }
    const float pattern=.5f+.25f*std::sin(x*.12f+std::sin(z*.055f))+.25f*std::cos(z*.09f-x*.04f);
    // Broad, deliberately skewed fields prevent the sampling lattice from reading as
    // rows.  The two negative lobes are sight lines: the river/bridge remain legible
    // from town without adding another exclusion system.
    const float riverCorridor=std::exp(-std::pow((x-(z-18.0f)*.075f)/7.5f,2.0f));
    const float northCorridor=std::exp(-std::pow((x+8.0f)/8.5f,2.0f))*
        std::exp(-std::pow((z-74.0f)/42.0f,2.0f));
    return std::clamp(density*.82f+pattern*.28f-riverCorridor*.28f-northCorridor*.18f,0.0f,1.0f);
}

float WoodlandField(float x,float z) {
    const float undulation=.5f+.22f*std::sin(x*.035f+z*.019f)+.18f*std::cos(z*.029f-x*.018f);
    // Woodland is heavier on the west bank and on the far hillside, but fades into
    // an asymmetric visual apron around the bridge approach.
    const float bankBias=x<0.0f?.08f:-.04f;
    const float bridgeSightline=std::exp(-std::pow((x-(z-8.0f)*.10f)/12.0f,2.0f));
    return std::clamp(undulation+bankBias-bridgeSightline*.16f,0.12f,.92f);
}

nature::TreeSpecies Species(Random& random,Biome biome,float x,float z) {
    const float choice=random.Unit();
    if (biome==Biome::Riparian) {
        return choice<.47f?nature::TreeSpecies::Birch:choice<.76f?nature::TreeSpecies::Beech:nature::TreeSpecies::Maple;
    }
    if (biome==Biome::Garden) return choice<.54f?nature::TreeSpecies::Maple:nature::TreeSpecies::Oak;
    const float cool=std::sin(x*.016f-z*.013f);
    if (choice<.18f && cool>-.3f) return nature::TreeSpecies::Hemlock;
    if (choice<.40f) return nature::TreeSpecies::Oak;
    if (choice<.64f) return nature::TreeSpecies::Beech;
    if (choice<.84f) return nature::TreeSpecies::Maple;
    return nature::TreeSpecies::Birch;
}

void Tree(Plan& plan,Random& random,float x,float z,Biome biome) {
    const float height=biome==Biome::Garden?random.Range(6.6f,9.4f):biome==Biome::Riparian?
        random.Range(8.1f,12.2f):random.Range(9.5f,16.5f);
    const auto species=Species(random,biome,x,z);
    plan.trees.push_back({species,{x,landscape::TerrainHeight(x,z),z},
        species==nature::TreeSpecies::Hemlock?height*1.12f:height,
        random.Range(.82f,1.14f),random.Range(-3.14159f,3.14159f),biome,
        static_cast<std::uint32_t>(random.Range(0,2.999f))});
}

} // namespace

bool IsPlantable(float x,float z,float clearance) noexcept {
    if (!std::isfinite(x) || !std::isfinite(z) || !std::isfinite(clearance) || clearance<0) return false;
    for (float dx:{-clearance,0.0f,clearance}) {
        for (float dz:{-clearance,0.0f,clearance}) {
            if (town::IsSceneryReserved(x+dx,z+dz)) return false;
        }
    }
    // Water and the inner gravel band stay free of trees and ordinary lawn plants.
    return std::abs(z-landscape::RiverCenter(x))>landscape::RiverHalfWidth(x)+.6f+clearance
        && landscape::TerrainSlope(x,z)<1.15f;
}

Plan BuildPlan(std::uint32_t seed) {
    Plan plan;
    Random random(seed);
    // Individual near and middle trees. A jittered grid enforces spacing; the authored
    // density field creates groves and clearings rather than a uniform scatter.
    for (float z=-36;z<117;z+=4.6f) {
        for (float x=-57;x<59;x+=4.6f) {
            const float px=x+random.Range(-1.25f,1.25f),pz=z+random.Range(-1.25f,1.25f);
            const float river=std::abs(pz-landscape::RiverCenter(px));
            const float density=GroveField(px,pz);
            if (random.Unit()>.13f+density*.48f || !IsPlantable(px,pz,.65f)) continue;
            Tree(plan,random,px,pz,river<10?Biome::Riparian:density>.45f?Biome::Woodland:Biome::Garden);
        }
    }
    // Individual surface guaranteed by MakeTerrain begins at z=-140; keep jitter inside it.
    constexpr float kIndividualTerrainMinZ=-137.5f;
    for (float z=kIndividualTerrainMinZ;z<294;z+=8.5f) {
        for (float x=-190;x<194;x+=8.5f) {
            const float px=x+random.Range(-2.4f,2.4f),pz=z+random.Range(-2.4f,2.4f);
            if (InTown(px,pz) || !IsPlantable(px,pz,.7f)) continue;
            const float field=WoodlandField(px,pz);
            if (random.Unit()>field*.78f) continue;
            const float river=std::abs(pz-landscape::RiverCenter(px));
            Tree(plan,random,px,pz,river<12?Biome::Riparian:Biome::Hillside);
        }
    }
    // Ground cover follows damp bands and sheltered green spaces; frequently cut garden
    // lawns are lower and less dense. No colliders are needed for these small plants.
    for (float z=-36.5f;z<117;z+=1.6f) {
        for (float x=-58;x<59;x+=1.6f) {
            const float px=x+random.Range(-.55f,.55f),pz=z+random.Range(-.55f,.55f);
            if (!IsPlantable(px,pz,.15f)) continue;
            const float river=std::abs(pz-landscape::RiverCenter(px));
            const float density=GroveField(px,pz);
            // Understory is selective: damp margins receive reeds/ferns, while the
            // authored corridors and town-facing lawns remain readable.
            const float corridor=std::exp(-std::pow((px-(pz-18.0f)*.075f)/7.5f,2.0f));
            if (random.Unit()>.19f+density*.48f+(river<7?.16f:0)-corridor*.16f) continue;
            const float pick=random.Unit();
            const auto kind=river<5 && pick<.55f?GroundCoverKind::Reed:
                river<12 && pick<.47f?GroundCoverKind::Fern:
                density>.5f && pick>.88f?GroundCoverKind::Shrub:GroundCoverKind::Grass;
            const float height=kind==GroundCoverKind::Reed?random.Range(.55f,.95f):
                kind==GroundCoverKind::Fern?random.Range(.35f,.62f):
                kind==GroundCoverKind::Shrub?random.Range(.65f,1.15f):random.Range(.14f,.38f);
            const float width=kind==GroundCoverKind::Fern?height*1.3f:kind==GroundCoverKind::Shrub?height:height*1.4f;
            plan.groundCover.push_back({{px,landscape::TerrainHeight(px,pz),pz},
                {width,height,width},random.Range(-3.14159f,3.14159f),kind});
        }
    }
    // Dense forest masses continue well beyond the individual-tree band. These 800-triangle
    // shared meshes replace 40 distant crowns each and remain instanced by variant.
    for (float z=-465;z<574;z+=26) {
        for (float x=-515;x<526;x+=29) {
            const float px=x+random.Range(-5,5),pz=z+random.Range(-5,5);
            if ((std::abs(px)<158 && pz>-127 && pz<259) || !IsPlantable(px,pz,9)) continue;
            const float distance=std::hypot(px,pz-45);
            const float hillside=std::clamp(.5f+.24f*std::sin(px*.012f+pz*.009f)+
                .18f*std::cos(pz*.017f),.18f,.88f);
            if (distance<175 || landscape::TerrainSlope(px,pz)>1.4f || random.Unit()>.68f+hillside*.12f) continue;
            const float scale=random.Range(.88f,1.28f);
            // A deterministic, low-amplitude anisotropy breaks the repeated circular
            // silhouette while preserving the cluster pivot, skirt depth, and draw budget.
            const float width=scale*random.Range(.92f,1.08f);
            const float depth=scale*random.Range(.92f,1.08f);
            // The deliberately deep skirt of the crown cluster overlaps the terrain;
            // it is a remote woodland volume, not a set of walkable floating trees.
            plan.forestClusters.push_back({{px,landscape::TerrainHeight(px,pz)-4.3f,pz},
                {width,random.Range(.85f,1.20f),depth},random.Range(-3.14159f,3.14159f),
                static_cast<std::uint32_t>(random.Range(0,2.999f))});
        }
    }
    return plan;
}

} // namespace hollow::game::vegetation
