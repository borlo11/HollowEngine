#include "Game/ValleyLandscape.h"
#include "Game/TownPlan.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace hollow::game::landscape {
namespace {
float Smooth(float low, float high, float value) noexcept {
    const float t = std::clamp((value - low) / (high - low), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

const std::array<TerrainPatch,25> kPatches=[] {
    std::array<TerrainPatch,25> patches{};
    for (unsigned row=0;row<5;++row) {
        for (unsigned column=0;column<5;++column) {
            const int distance=std::max(std::abs(static_cast<int>(row)-2),std::abs(static_cast<int>(column)-2));
            const float x=-560.0f+static_cast<float>(column)*224.0f;
            const float z=-512.0f+static_cast<float>(row)*224.0f;
            patches[row*5+column]={x,x+224,z,z+224,distance==0?2.0f:distance==1?4.0f:8.0f};
        }
    }
    return patches;
}();

std::array<float, 3> Normal(float x, float z) noexcept {
    constexpr float sample = .15f;
    const float dx = (TerrainHeight(x + sample, z) - TerrainHeight(x - sample, z)) / (2 * sample);
    const float dz = (TerrainHeight(x, z + sample) - TerrainHeight(x, z - sample)) / (2 * sample);
    const float inverse = 1.0f / std::sqrt(dx * dx + 1.0f + dz * dz);
    return {-dx * inverse, inverse, -dz * inverse};
}
}

float TerrainHeight(float x, float z) noexcept {
    const auto bounds = town::kPlayableArea;
    const float dx = std::max(std::max(bounds.minX - x, x - bounds.maxX), 0.0f);
    const float dz = std::max(std::max(bounds.minZ - z, z - bounds.maxZ), 0.0f);
    const float outside = std::hypot(dx, dz);
    // The town pad stays exactly level with the physics floor. Outside it a broad shoulder lifts
    // into rolling foothills, then two distant bands build the Appalachian rim. Nothing starts as
    // a Gaussian wall beside the last house.
    const float shoulder=17.0f*Smooth(2.0f,90.0f,outside);
    const float foothills=58.0f*Smooth(95.0f,380.0f,outside);
    const float rim=52.0f*Smooth(320.0f,660.0f,outside);
    // Positive-only ridge variation breaks the radial bowl without dipping measurable crests.
    const float ridges=(12.0f+7.0f*std::sin(x*.0061f+z*.0023f+1.3f)
        +5.0f*std::sin(x*.0033f-z*.0048f+.4f))*Smooth(100.0f,280.0f,outside);
    const float folds=(2.2f*std::sin(x*.024f+z*.016f)+1.3f*std::sin(x*.051f-z*.031f+1.1f))
        *Smooth(36.0f,170.0f,outside);
    const float relief=shoulder+foothills+rim+ridges+folds;
    // The creek runs in a valley whose walls scale with the local relief: a readable brook near
    // town, a broad river gorge in the hills, never a vertical slot.
    const float halfWidth=RiverHalfWidth(x);
    const float riverDistance=std::abs(z-RiverCenter(x));
    const float valleyInner=halfWidth+5.0f;
    const float valleyOuter=valleyInner+22.0f+relief*1.45f;
    const float valley=Smooth(valleyInner,valleyOuter,riverDistance);
    // The 0.9m cut stays inside the physical bed: it reaches Y=0 before z=11.8/20.2 at every
    // bridge, and only the water footprint is below the surface.
    const float channel=1.0f-Smooth(halfWidth-1.05f,halfWidth+1.35f,riverDistance);
    return relief*valley-.9f*channel;
}

float TerrainSlope(float x,float z) noexcept {
    constexpr float sample=.5f;
    const float dx=(TerrainHeight(x+sample,z)-TerrainHeight(x-sample,z))/(2*sample);
    const float dz=(TerrainHeight(x,z+sample)-TerrainHeight(x,z-sample))/(2*sample);
    return std::hypot(dx,dz);
}

float RiverCenter(float x) noexcept {
    const float core=.18f*std::sin(x*3.14159265359f/34.0f);
    const float distance=std::abs(x);
    const float reach=Smooth(58.0f,120.0f,distance);
    // A deliberate meander begins just beyond the last bridge. It swings the creek away from the
    // eastern hillside and then back through the valley, while every in-town centre stays at 16.
    const float bend=-26.0f*std::sin((distance-58.0f)/40.0f);
    return 16.0f+core+reach*bend;
}

float RiverHalfWidth(float x) noexcept {
    const float inner=2.48f+.12f*std::pow(std::sin(x*.16f),2.0f);
    return inner+Smooth(62,210,std::abs(x))*(2.4f+.9f*std::sin(x*.019f));
}

std::span<const TerrainPatch> TerrainPatches() noexcept { return kPatches; }

TerrainMaterialKind TerrainMaterial(const TerrainPatch& patch) noexcept {
    const float x = (patch.minX + patch.maxX) * .5f;
    const float z = (patch.minZ + patch.maxZ) * .5f;
    // Broad deterministic woodland pockets, with a river/slope exclusion so the material
    // reads as coverage rather than a single decal. Boundaries are patch-aligned and therefore
    // introduce no coplanar overlay or Z fighting.
    const float forestNoise = std::sin(x * .021f + z * .013f) + .55f * std::cos(x * .009f - z * .027f);
    const float riverDistance = std::abs(z - RiverCenter(x));
    const float slope = TerrainSlope(x, z);
    const auto bounds = town::kPlayableArea;
    const float dx = std::max(std::max(bounds.minX - x, x - bounds.maxX), 0.0f);
    const float dz = std::max(std::max(bounds.minZ - z, z - bounds.maxZ), 0.0f);
    const float outerDistance = std::hypot(dx, dz);
    // Patch centres do not necessarily land on the steepest part of a shoulder.  Classify
    // exposed outer shoulders as stone as well as genuinely steep ground, so the material
    // coverage remains representative at the coarse patch scale (without changing geometry).
    const bool rockyShoulder = outerDistance > 70.0f && slope > .38f;
    const bool distantRidge = outerDistance > 300.0f && slope > .18f;
    if (rockyShoulder || distantRidge || slope > .72f) return TerrainMaterialKind::Stone;
    if (forestNoise > .35f && riverDistance > 13.0f && slope < .42f) return TerrainMaterialKind::ForestLitter;
    return TerrainMaterialKind::Grass;
}

MeshData MakeTerrainPatch(const TerrainPatch& patch) {
    if (!std::isfinite(patch.minX) || !std::isfinite(patch.maxX) || !std::isfinite(patch.minZ)
            || !std::isfinite(patch.maxZ) || !std::isfinite(patch.step) || patch.step<=0
            || patch.maxX<=patch.minX || patch.maxZ<=patch.minZ
            || (patch.maxX-patch.minX)/patch.step>1024 || (patch.maxZ-patch.minZ)/patch.step>1024) {
        throw std::invalid_argument("invalid terrain patch bounds or sampling step");
    }
    const auto columns=static_cast<std::uint32_t>(std::ceil((patch.maxX-patch.minX)/patch.step))+1;
    const auto rows=static_cast<std::uint32_t>(std::ceil((patch.maxZ-patch.minZ)/patch.step))+1;
    MeshData mesh;
    mesh.vertices.reserve(static_cast<std::size_t>(columns)*rows);
    for (std::uint32_t row=0;row<rows;++row) {
        const float z=patch.minZ+(patch.maxZ-patch.minZ)*static_cast<float>(row)/static_cast<float>(rows-1);
        for (std::uint32_t column=0;column<columns;++column) {
            const float x=patch.minX+(patch.maxX-patch.minX)*static_cast<float>(column)/static_cast<float>(columns-1);
            const float slope=TerrainSlope(x,z);
            const float tone=.88f+.04f*std::sin(x*.11f+z*.037f)+.035f*std::cos(z*.08f-x*.019f);
            // Large dry shale shoulders separate some woodland masses from the valley lawn.
            const float shale=Smooth(.55f,1.4f,slope)*.34f;
            mesh.vertices.emplace_back(std::array<float,3>{x,TerrainHeight(x,z),z},
                std::array<float,4>{tone*(.93f+shale*.16f),tone*(1-shale*.12f),tone*(.88f+shale*.18f),1},
                std::array<float,2>{x*.24f,z*.24f},Normal(x,z));
        }
    }
    for (std::uint32_t row=0;row+1<rows;++row) {
        for (std::uint32_t column=0;column+1<columns;++column) {
            const auto a=row*columns+column;
            mesh.indices.insert(mesh.indices.end(),{a,a+columns,a+columns+1,a,a+columns+1,a+1});
        }
    }
    // A short vertical skirt closes T-junctions where neighbouring patches use coarser grids.
    const auto edge=[&](std::uint32_t a,std::uint32_t b) {
        auto va=mesh.vertices[a],vb=mesh.vertices[b];
        const float dx=vb.position[0]-va.position[0],dz=vb.position[2]-va.position[2];
        const float inverse=1.0f/std::hypot(dx,dz);
        const std::array<float,3> normal{-dz*inverse,0,dx*inverse};
        va.normal=vb.normal=normal;
        const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back(va);mesh.vertices.push_back(vb);
        va.position[1]-=4;vb.position[1]-=4;
        mesh.vertices.push_back(va);mesh.vertices.push_back(vb);
        mesh.indices.insert(mesh.indices.end(),{first,first+2,first+1,first+1,first+2,first+3});
    };
    for (std::uint32_t i=0;i+1<columns;++i) {
        edge(i+1,i);edge((rows-1)*columns+i,(rows-1)*columns+i+1);
    }
    for (std::uint32_t i=0;i+1<rows;++i) {
        edge(i*columns,(i+1)*columns);edge((i+2)*columns-1,(i+1)*columns-1);
    }
    return mesh;
}

float TrailCenter(float z) noexcept {
    return .36f * std::sin(z * .073f) + .10f * std::sin(z * .21f);
}

MeshData MakeTerrain() {
    constexpr std::uint32_t columns = 201;
    constexpr std::uint32_t rows = 221;
    MeshData mesh;
    mesh.vertices.reserve(columns * rows);
    mesh.indices.reserve((columns - 1) * (rows - 1) * 6);
    for (std::uint32_t row = 0; row < rows; ++row) {
        const float z = -140.0f + static_cast<float>(row) * 2.0f;
        for (std::uint32_t column = 0; column < columns; ++column) {
            const float x = -200.0f + static_cast<float>(column) * 2.0f;
            const float tone = .88f + .06f * std::sin(x * .17f + std::sin(z * .09f))
                + .04f * std::cos(z * .13f - x * .05f);
            mesh.vertices.emplace_back(std::array<float, 3>{x, TerrainHeight(x, z), z},
                std::array<float, 4>{tone * .94f, tone, tone * .90f, 1.0f},
                std::array<float, 2>{x * .24f, z * .24f}, Normal(x, z));
        }
    }
    for (std::uint32_t row = 0; row + 1 < rows; ++row) {
        for (std::uint32_t column = 0; column + 1 < columns; ++column) {
            const std::uint32_t a = row * columns + column;
            for (const auto index : {a, a + columns, a + columns + 1, a, a + columns + 1, a + 1}) {
                mesh.indices.push_back(index);
            }
        }
    }
    return mesh;
}

MeshData MakeTrail() {
    constexpr std::uint32_t columns = 9;
    constexpr std::uint32_t rows = 177;
    MeshData mesh;
    for (std::uint32_t row = 0; row < rows; ++row) {
        const float z = -14.0f + static_cast<float>(row) * .5f;
        const float edge = .07f * std::sin(z * 1.3f) + .04f * std::sin(z * 3.1f);
        for (std::uint32_t column = 0; column < columns; ++column) {
            const float u = static_cast<float>(column) / static_cast<float>(columns - 1);
            const float x = TrailCenter(z) + (u * 2.0f - 1.0f) * (2.08f + edge);
            const float shoulder = .78f + .22f * std::sin(u * 3.14159265f);
            mesh.vertices.emplace_back(std::array<float, 3>{x, TerrainHeight(x, z) + .025f, z},
                std::array<float, 4>{shoulder, shoulder, shoulder, 1.0f},
                std::array<float, 2>{u, z * .16f}, std::array<float, 3>{0, 1, 0});
        }
    }
    for (std::uint32_t row = 0; row + 1 < rows; ++row) {
        const float z = -14.0f + (static_cast<float>(row) + .5f) * .5f;
        if (z > 12.75f && z < 19.25f) continue; // the real bridge occupies the opening
        for (std::uint32_t column = 0; column + 1 < columns; ++column) {
            const auto a = row * columns + column;
            for (const auto index : {a, a + columns, a + columns + 1, a, a + columns + 1, a + 1}) {
                mesh.indices.push_back(index);
            }
        }
    }
    return mesh;
}

MeshData MakeCreek() {
    MeshData mesh;
    constexpr unsigned columns=561;
    constexpr unsigned across=7;
    for (unsigned i=0;i<columns;++i) {
        const float x=-560.0f+static_cast<float>(i)*2;
        for (unsigned j=0;j<across;++j) {
            const float side=-1.0f+2.0f*static_cast<float>(j)/static_cast<float>(across-1);
            const float z=RiverCenter(x)+side*RiverHalfWidth(x);
            // The creek is deliberately built from several oblique flow bands rather than
            // one x-aligned repeat.  Keep this displacement small at the lip: the bank mesh
            // remains the authority for the waterline and the physical bed is untouched.
            const float warpedSide=side + .12f*std::sin(x*.023f + side*2.7f)
                + .06f*std::sin(x*.071f-side*5.1f);
            const float wave = .021f * std::sin(x * .105f + warpedSide * 4.1f
                    + .32f*std::sin(x*.017f-side*1.9f))
                + .014f * std::sin(x * .041f - warpedSide * 8.7f
                    + std::sin(x * .017f + side*2.3f))
                + .007f * std::cos(x*.19f + warpedSide*2.1f);
            // The bank wet lip is the shared waterline contract.  Keep the creek
            // boundary on that exact line; the multi-scale wave remains on the
            // interior columns where it cannot expose a seam against the banks.
            const float y = std::abs(side) == 1.0f
                ? kRiverWaterLevel + .018f
                : kRiverWaterLevel + wave * (1.0f - .35f * std::abs(side));
            // Shallower, warmer shoulders and a cooler centre communicate a shallow creek;
            // the cross-flow modulation prevents a repeated set of x-aligned bands.
            const float depth=1.0f-std::abs(side);
            const float shimmer = .036f * std::sin(x * .073f + warpedSide * 6.2f
                    + .25f*std::cos(x*.013f))
                + .024f * std::cos(x * .031f - warpedSide * 3.4f)
                + .012f * std::sin(x*.17f + side*1.7f);
            const float u=x*.13f + side*.31f + std::sin(x*.027f+side)*.16f
                + .08f*std::sin(x*.061f-side*3.0f);
            const float v=side*.72f + std::cos(x*.039f+side*.8f)*.18f
                + .11f*std::sin(x*.047f+side*4.0f);
            mesh.vertices.emplace_back(std::array<float,3>{x,y,z},
                std::array<float,4>{.79f-depth*.12f+shimmer,.88f-depth*.03f+shimmer,
                    .80f+depth*.07f+shimmer*1.25f,1},
                std::array<float,2>{u,v},std::array<float,3>{0,1,0});
        }
        if (i>0) {
            for (unsigned j=0;j+1<across;++j) {
                const auto a=(i-1)*across+j;
                mesh.indices.insert(mesh.indices.end(),{a,a+1,a+across+1,a,a+across+1,a+across});
            }
        }
    }
    return mesh;
}

MeshData MakeRiverBanks() {
    MeshData mesh;
    for (float side:{-1.0f,1.0f}) {
        const auto offset=static_cast<std::uint32_t>(mesh.vertices.size());
        constexpr unsigned columns=561;
        for (unsigned i=0;i<columns;++i) {
            const float x=-560.0f+static_cast<float>(i)*2;
            const float width=RiverHalfWidth(x);
            for (unsigned j=0;j<3;++j) {
                  const float outward=static_cast<float>(j)*.28f;
                  const float irregular=.07f*std::sin(x*1.7f)+.045f*std::sin(x*3.7f+.4f);
                  // Keep every row on the dry side of the wet lip. The old j==1
                  // expression could become negative when the bank irregularity
                  // was at its minimum, folding the middle strip back into the
                  // channel. Preserve the lip and clamp the middle row; the
                  // outer row has enough clearance to remain beyond it.
                  const float lateral=j==0?0.0f:j==1
                      ?std::max(.001f,.08f+irregular):.36f+irregular;
                  const float z=RiverCenter(x)+side*(width+lateral);
                 // Pin the wet bank lip to the waterline. This removes the deterministic submerged
                 // strip between the water mesh and the independently shaded bank mesh.
                 const float y=j==0?kRiverWaterLevel+.018f:TerrainHeight(x,z)+.018f;
                 const float wet=j==0?.68f:j==1?.83f:.94f;
                mesh.vertices.emplace_back(std::array<float,3>{x,y,z},
                    std::array<float,4>{wet,wet*.97f,wet*.87f,1},
                    std::array<float,2>{x*.65f,outward*.65f},Normal(x,z));
            }
             if (i>0) {
                 const auto addUpward = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c) {
                     const auto& pa=mesh.vertices[a].position;
                     const auto& pb=mesh.vertices[b].position;
                     const auto& pc=mesh.vertices[c].position;
                     const float up=(pb[2]-pa[2])*(pc[0]-pa[0])
                         -(pb[0]-pa[0])*(pc[2]-pa[2]);
                     if (up>0) mesh.indices.insert(mesh.indices.end(),{a,b,c});
                     else mesh.indices.insert(mesh.indices.end(),{a,c,b});
                 };
                 for (unsigned j=0;j<2;++j) {
                     const auto a=offset+(i-1)*3+j;
                     if (side>0) {
                         addUpward(a,a+1,a+4); addUpward(a,a+4,a+3);
                     } else {
                         addUpward(a,a+4,a+1); addUpward(a,a+3,a+4);
                     }
                 }
             }
        }
    }
    return mesh;
}

} // namespace hollow::game::landscape
