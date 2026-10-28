#include "Engine/Assets/AssetPath.h"
#include "Engine/Assets/AssetResolver.h"
#include "Engine/Assets/MeshData.h"
#include "Engine/Assets/MeshOptimizer.h"
#include "Engine/Assets/ModelLoader.h"

#include "TestFiles.h"
#include "TestSupport.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <random>
#include <sstream>
#include <vector>

using namespace hollow;
using namespace hollow::test;

namespace {

using VertexBits = std::array<std::uint32_t, 12>;
using TriangleBits = std::array<VertexBits, 3>;

// Compare full vertex attributes, orientation and multiplicity, allowing cyclic corner rotation
// and triangle order changes. Bit comparison also covers legal non-finite fallback normals.
std::vector<TriangleBits> OrientedTriangles(const MeshData& mesh) {
    std::vector<TriangleBits> result;
    for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
        TriangleBits triangle;
        for (std::size_t corner = 0; corner < 3; ++corner) {
            triangle[corner] = std::bit_cast<VertexBits>(mesh.vertices[mesh.indices[i + corner]]);
        }
        TriangleBits canonical = triangle;
        for (int rotation = 0; rotation < 2; ++rotation) {
            std::rotate(triangle.begin(), triangle.begin() + 1, triangle.end());
            canonical = std::min(canonical, triangle);
        }
        result.push_back(canonical);
    }
    std::sort(result.begin(), result.end());
    return result;
}

bool SameMesh(const MeshData& a, const MeshData& b) {
    return a.indices == b.indices && a.vertices.size() == b.vertices.size()
        && (a.vertices.empty() || std::memcmp(a.vertices.data(), b.vertices.data(),
            a.vertices.size() * sizeof(ColoredVertex)) == 0);
}

void RequireBounds(const MeshBounds& a, const MeshBounds& b) {
    RequireEqual(a.min.x, b.min.x, "min x");
    RequireEqual(a.min.y, b.min.y, "min y");
    RequireEqual(a.min.z, b.min.z, "min z");
    RequireEqual(a.max.x, b.max.x, "max x");
    RequireEqual(a.max.y, b.max.y, "max y");
    RequireEqual(a.max.z, b.max.z, "max z");
}

MeshData ShuffledGrid() {
    constexpr std::uint32_t side = 32;
    MeshData mesh;
    for (std::uint32_t y = 0; y <= side; ++y) {
        for (std::uint32_t x = 0; x <= side; ++x) {
            mesh.vertices.emplace_back(std::array<float, 3>{float(x), float(y), 0.0f},
                std::array<float, 4>{1, 1, 1, 1}, std::array<float, 2>{float(x) / side, float(y) / side},
                std::array<float, 3>{0, 0, -1});
        }
    }
    std::vector<std::array<std::uint32_t, 3>> triangles;
    for (std::uint32_t y = 0; y < side; ++y) {
        for (std::uint32_t x = 0; x < side; ++x) {
            const std::uint32_t a = y * (side + 1) + x;
            triangles.push_back({a, a + side + 2, a + 1});
            triangles.push_back({a, a + side + 1, a + side + 2});
        }
    }
    std::mt19937 random(42);
    std::shuffle(triangles.begin(), triangles.end(), random);
    for (const auto& triangle : triangles) {
        mesh.indices.insert(mesh.indices.end(), triangle.begin(), triangle.end());
    }
    return mesh;
}

std::size_t LruMisses(const MeshData& mesh) {
    std::vector<std::uint32_t> cache;
    std::size_t misses = 0;
    for (const std::uint32_t index : mesh.indices) {
        const auto found = std::find(cache.begin(), cache.end(), index);
        if (found == cache.end()) {
            ++misses;
            if (cache.size() == 16) {
                cache.pop_back();
            }
        } else {
            cache.erase(found);
        }
        cache.insert(cache.begin(), index);
    }
    return misses;
}

void RequireEquivalentImport(const AssetResolver& resolver, const char* file) {
    const auto path = RequireValue(AssetPath::Parse(file));
    ModelLoadOptions originalOptions;
    originalOptions.optimizeMeshes = false;
    const auto original = RequireValue(LoadModelData(resolver, path, originalOptions));
    const auto optimized = RequireValue(LoadModelData(resolver, path));
    RequireEqual(original.parts.size(), optimized.parts.size(), "part count");
    RequireEqual(original.materials.size(), optimized.materials.size(), "material count");
    RequireEqual(original.warnings, optimized.warnings, "parser/material warnings");
    RequireEqual(original.stats.faces, optimized.stats.faces, "source face statistics");
    RequireEqual(original.stats.triangles, optimized.stats.triangles, "source triangle statistics");
    RequireBounds(original.bounds, optimized.bounds);
    for (std::size_t i = 0; i < original.materials.size(); ++i) {
        const auto& a = original.materials[i];
        const auto& b = optimized.materials[i];
        RequireEqual(a.name, b.name, "material name");
        RequireEqual(a.diffuse, b.diffuse, "diffuse color");
        RequireEqual(a.diffuseTexture, b.diffuseTexture, "texture reference");
        RequireEqual(a.isDefault, b.isDefault, "default material flag");
    }
    for (std::size_t i = 0; i < original.parts.size(); ++i) {
        const auto& a = original.parts[i];
        const auto& b = optimized.parts[i];
        RequireEqual(a.name, b.name, "part name/order");
        RequireEqual(a.materialIndex, b.materialIndex, "part material assignment");
        RequireBounds(a.bounds, b.bounds);
        RequireOk(ValidateMeshData(b.mesh));
        Require(OrientedTriangles(a.mesh) == OrientedTriangles(b.mesh), "all oriented imported attributes preserved");
        const auto expected = RequireValue(OptimizeMeshData(a.mesh));
        Require(SameMesh(b.mesh, expected), "default loader invokes the optimization pass");
    }
}

} // namespace

HOLLOW_TEST(MeshOptimizer_MergesOnlyIdenticalVerticesAndKeepsDuplicateTriangles) {
    const auto box = RequireValue(MakeBoxMeshData({-1, -1, -1}, {1, 1, 1}));
    MeshData source;
    for (std::uint32_t copy = 0; copy < 5; ++copy) {
        for (std::uint32_t corner = 0; corner < 3; ++corner) {
            auto vertex = box.vertices[box.indices[corner]];
            if (corner == 0) {
                if (copy == 2) vertex.uv[0] += 0.25f;
                if (copy == 3) vertex.normal = {1, 0, 0};
                if (copy == 4) vertex.color[0] = 0.25f;
            }
            source.vertices.push_back(vertex);
            source.indices.push_back(copy * 3 + corner);
        }
    }
    source.vertices.push_back(box.vertices.back()); // deliberately unreferenced
    const MeshData before = source;
    const auto optimized = RequireValue(OptimizeMeshData(source));
    RequireEqual(optimized.vertices.size(), std::size_t{6}, "exact duplicates/unused removed, UV/normal/color seams retained");
    RequireEqual(optimized.TriangleCount(), std::size_t{5}, "duplicate triangle is retained");
    Require(OrientedTriangles(source) == OrientedTriangles(optimized), "every vertex attribute and winding retained");
    Require(SameMesh(source, before), "source remains unchanged");
}

HOLLOW_TEST(MeshOptimizer_PreservesBoxHardEdgesAndBounds) {
    const auto box = RequireValue(MakeBoxMeshData({-2, -3, -4}, {5, 6, 7}));
    const auto optimized = RequireValue(OptimizeMeshData(box));
    RequireEqual(optimized.vertices.size(), std::size_t{24}, "six hard-edged faces");
    Require(OrientedTriangles(box) == OrientedTriangles(optimized), "clockwise box faces preserved");
    RequireBounds(ComputeBounds(box.vertices), ComputeBounds(optimized.vertices));
}

HOLLOW_TEST(MeshOptimizer_ImprovesLocalityOnShuffledGeometryWithoutLoss) {
    const MeshData grid = ShuffledGrid();
    const auto optimized = RequireValue(OptimizeMeshData(grid));
    const std::size_t before = LruMisses(grid);
    const std::size_t after = LruMisses(optimized);
    std::cout << "  shuffled grid: 16-entry LRU misses " << before << " -> " << after << '\n';
    Require(after < before / 2, "substantial locality improvement on this intentionally shuffled fixture");
    Require(OrientedTriangles(grid) == OrientedTriangles(optimized), "grid geometry and attributes unchanged");
    RequireOk(ValidateMeshData(optimized));
}

HOLLOW_TEST(MeshOptimizer_IsDeterministic) {
    const auto source = ShuffledGrid();
    const auto first = RequireValue(OptimizeMeshData(source));
    const auto second = RequireValue(OptimizeMeshData(source));
    Require(SameMesh(first, second), "identical input produces identical buffers");
}

HOLLOW_TEST(MeshOptimizer_RejectsInvalidDataBeforeTheLibrary) {
    RequireError(OptimizeMeshData({}), ErrorCode::CorruptData, "no vertices");
    const auto box = RequireValue(MakeBoxMeshData({-1, -1, -1}, {1, 1, 1}));
    auto broken = box;
    broken.indices[0] = static_cast<std::uint32_t>(broken.vertices.size());
    RequireError(OptimizeMeshData(broken), ErrorCode::OutOfRange, "index");
    broken = box;
    broken.indices.pop_back();
    RequireError(OptimizeMeshData(broken), ErrorCode::CorruptData, "multiple of three");
    broken = box;
    broken.vertices[0].position[0] = std::numeric_limits<float>::quiet_NaN();
    RequireError(OptimizeMeshData(broken), ErrorCode::CorruptData, "position");
    broken = box;
    broken.vertices[0].uv[0] = std::numeric_limits<float>::infinity();
    RequireError(OptimizeMeshData(broken), ErrorCode::CorruptData, "texture coordinates");
}

HOLLOW_TEST(MeshOptimizer_PreservesLegalFallbackNormalBits) {
    auto source = RequireValue(MakeBoxMeshData({-1, -1, -1}, {1, 1, 1}));
    source.vertices[0].normal = {std::numeric_limits<float>::quiet_NaN(), 0, 0};
    const auto optimized = RequireValue(OptimizeMeshData(source));
    Require(OrientedTriangles(source) == OrientedTriangles(optimized), "non-finite fallback normal bits preserved");
}

HOLLOW_TEST(MeshOptimizer_DefaultImportPreservesFixtureMaterialsAndGeometry) {
    const auto resolver = RequireValue(AssetResolver::Create(TestFixturesDirectory()));
    for (const char* file : {"Models/cube.obj", "Models/quad.obj", "Models/multi_object.obj",
             "Models/missing_normals.obj", "Models/negative_indices.obj"}) {
        RequireEquivalentImport(resolver, file);
    }
}

HOLLOW_TEST(MeshOptimizer_DefaultImportPreservesShippedAsset) {
    const auto resolver = RequireValue(AssetResolver::Create(TestAssetsDirectory()));
    RequireEquivalentImport(resolver, "Models/hollow_obelisk.obj");
}

HOLLOW_TEST(MeshOptimizer_LoaderOptOutRetainsParserOrdering) {
    const MeshData grid = ShuffledGrid();
    std::ostringstream obj;
    for (const auto& vertex : grid.vertices) {
        obj << "v " << vertex.position[0] << ' ' << vertex.position[1] << " 0\n";
    }
    obj << "vn 0 0 1\n";
    for (std::size_t i = 0; i < grid.indices.size(); i += 3) {
        obj << "f " << grid.indices[i] + 1 << "//1 " << grid.indices[i + 1] + 1
            << "//1 " << grid.indices[i + 2] + 1 << "//1\n";
    }
    TempDirectory directory;
    directory.Write("grid.obj", obj.str());
    const auto resolver = RequireValue(AssetResolver::Create(directory.Path()));
    const auto path = RequireValue(AssetPath::Parse("grid.obj"));
    ModelLoadOptions options;
    options.optimizeMeshes = false;
    const auto raw = RequireValue(LoadModelData(resolver, path, options));
    const auto parsed = RequireValue(ParseObj(obj.str()));
    Require(SameMesh(raw.parts[0].mesh, parsed.parts[0].mesh), "opt-out retains original parser buffers");
    const auto optimized = RequireValue(LoadModelData(resolver, path));
    Require(!SameMesh(raw.parts[0].mesh, optimized.parts[0].mesh), "default import changes shuffled buffer layout");
    RequireEquivalentImport(resolver, "grid.obj");
}

int main(int argc, char** argv) {
    // Optional one-off validation of a real exported OBJ, without binding tests to a PC path.
    if (argc == 3 && std::string_view(argv[1]) == "--import") {
        try {
            const auto file = std::filesystem::absolute(argv[2]);
            const auto resolver = RequireValue(AssetResolver::Create(file.parent_path()));
            const auto name = file.filename().string();
            RequireEquivalentImport(resolver, name.c_str());
            const auto model = RequireValue(LoadModelData(resolver, RequireValue(AssetPath::Parse(name))));
            std::cout << "PASS: imported " << file.string() << " (" << model.parts.size()
                << " parts, " << model.VertexCount() << " vertices, " << model.TriangleCount()
                << " triangles); optimized/original geometry, attributes and materials match.\n";
            return 0;
        } catch (const std::exception& error) {
            std::cerr << "FAIL: " << error.what() << '\n';
            return 1;
        }
    }
    return hollow::test::RunAll("HollowMeshOptimizerTests", argc, argv);
}
