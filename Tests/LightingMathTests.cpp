// CPU-only tests of the lighting pipeline: vertex and constant-buffer layouts, the normal matrix,
// camera position extraction, light packing and every validation rule. No window, no GPU.

#include "Engine/Assets/AssetPath.h"
#include "Engine/Assets/MipChain.h"
#include "Engine/Renderer/ColoredVertex.h"
#include "Engine/Renderer/Lighting.h"
#include "Engine/Renderer/LightingMath.h"
#include "Engine/Renderer/ShaderConstants.h"
#include "Engine/World/Camera.h"

#include "TestPaths.h"
#include "TestSupport.h"

#include <DirectXMath.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <utility>

using namespace hollow;
using namespace hollow::test;
using namespace DirectX;

namespace {

constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();
constexpr float kInf = std::numeric_limits<float>::infinity();

XMFLOAT4X4 Store(FXMMATRIX matrix) {
    XMFLOAT4X4 result;
    XMStoreFloat4x4(&result, matrix);
    return result;
}

// Row-vector product n * M for the upper-left 3x3 of M.
std::array<double, 3> RowTimes(const std::array<double, 3>& n, const XMFLOAT4X4& m) {
    std::array<double, 3> out{};
    for (int column = 0; column < 3; ++column) {
        for (int row = 0; row < 3; ++row) {
            out[static_cast<std::size_t>(column)] += n[static_cast<std::size_t>(row)] * m.m[row][column];
        }
    }
    return out;
}

// Column-vector product M * v for the upper-left 3x3 of M (the wrong convention for this engine).
std::array<double, 3> TimesColumn(const XMFLOAT4X4& m, const std::array<double, 3>& v) {
    std::array<double, 3> out{};
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            out[static_cast<std::size_t>(row)] += m.m[row][column] * v[static_cast<std::size_t>(column)];
        }
    }
    return out;
}

double Dot3(const std::array<double, 3>& a, const std::array<double, 3>& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

double Length3(const std::array<double, 3>& a) { return std::sqrt(Dot3(a, a)); }

// Deterministic pseudo-random numbers in [0, 1) (so failures reproduce).
class Lcg {
public:
    explicit Lcg(std::uint32_t seed) : state_(seed) {}
    double Next() {
        state_ = state_ * 1664525u + 1013904223u;
        return static_cast<double>(state_ >> 8) / static_cast<double>(1u << 24);
    }
    double Range(double low, double high) { return low + (high - low) * Next(); }

private:
    std::uint32_t state_;
};

void RequireMatrixNear(const XMFLOAT4X4& actual, const XMFLOAT4X4& expected, double tolerance,
        const std::string& what) {
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            RequireNear(actual.m[row][column], expected.m[row][column], tolerance,
                what + " element [" + std::to_string(row) + "][" + std::to_string(column) + "]");
        }
    }
}

FrameLighting OneLight(DirectionalLight light) {
    FrameLighting lighting;
    lighting.directionalLights[0] = light;
    lighting.directionalLightCount = 1;
    return lighting;
}

const XMFLOAT4X4 kIdentity = Store(XMMatrixIdentity());

} // namespace

// ---------------------------------------------------------------------------------------------
// Vertex and constant-buffer layouts
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(Vertex_LayoutIs48BytesWithNormalLast) {
    RequireEqual(sizeof(ColoredVertex), std::size_t{48}, "vertex size");
    RequireEqual(offsetof(ColoredVertex, position), std::size_t{0}, "position offset");
    RequireEqual(offsetof(ColoredVertex, color), std::size_t{12}, "color offset");
    RequireEqual(offsetof(ColoredVertex, uv), std::size_t{28}, "uv offset");
    RequireEqual(offsetof(ColoredVertex, normal), std::size_t{36}, "normal offset");

    const ColoredVertex vertex({1.0f, 2.0f, 3.0f}, {0.1f, 0.2f, 0.3f, 0.4f}, {0.5f, 0.6f}, {0.0f, 1.0f, 0.0f});
    RequireEqual(vertex.position[2], 3.0f, "position z");
    RequireEqual(vertex.color[3], 0.4f, "color alpha");
    RequireEqual(vertex.uv[1], 0.6f, "uv v");
    RequireEqual(vertex.normal[1], 1.0f, "normal y");

    const ColoredVertex empty;
    RequireEqual(empty.color[0], 1.0f, "a default vertex is white");
    RequireEqual(HasUsableNormal(empty), false, "a default vertex has no normal");
}

HOLLOW_TEST(Vertex_UsableNormalRange) {
    const auto withNormal = [](float x, float y, float z) {
        return ColoredVertex({0, 0, 0}, {1, 1, 1, 1}, {0, 0}, {x, y, z});
    };
    Require(HasUsableNormal(withNormal(0, 1, 0)), "unit normal");
    Require(HasUsableNormal(withNormal(2, 0, 0)), "normals need not be unit length");
    Require(HasUsableNormal(withNormal(1e10f, 0, 0)), "large normal");
    Require(HasUsableNormal(withNormal(1e-10f, 0, 0)), "small normal");
    Require(!HasUsableNormal(withNormal(0, 0, 0)), "zero normal");
    Require(!HasUsableNormal(withNormal(kNaN, 0, 1)), "NaN component");
    Require(!HasUsableNormal(withNormal(0, kInf, 0)), "infinite component");
    Require(!HasUsableNormal(withNormal(1e20f, 0, 0)), "overflowing length");
    Require(!HasUsableNormal(withNormal(1e-20f, 0, 0)), "vanishing length");
}

HOLLOW_TEST(Constants_LayoutsMatchTheHlslCbuffers) {
    RequireEqual(sizeof(ObjectConstants), std::size_t{192}, "b0 size");
    RequireEqual(offsetof(ObjectConstants, worldViewProjection), std::size_t{0}, "wvp offset");
    RequireEqual(offsetof(ObjectConstants, world), std::size_t{64}, "world offset");
    RequireEqual(offsetof(ObjectConstants, normalMatrix), std::size_t{128}, "normal matrix offset");
    RequireEqual(sizeof(MaterialConstants), std::size_t{64}, "b1 size");
    RequireEqual(offsetof(MaterialConstants, specularIntensity), std::size_t{16}, "specular offset");
    RequireEqual(offsetof(MaterialConstants, shininess), std::size_t{20}, "shininess offset");
    RequireEqual(sizeof(FrameConstants), std::size_t{416}, "b2 size");
    RequireEqual(offsetof(FrameConstants, ambientColor), std::size_t{16}, "ambient offset");
    RequireEqual(offsetof(FrameConstants, lightDirection), std::size_t{32}, "light direction offset");
    RequireEqual(offsetof(FrameConstants, lightColor), std::size_t{96}, "light color offset");
    RequireEqual(offsetof(FrameConstants, shadowViewProjection), std::size_t{160}, "shadow matrix offset");
    RequireEqual(offsetof(FrameConstants, shadowParams), std::size_t{224}, "shadow parameters offset");
    RequireEqual(offsetof(FrameConstants, fogColor), std::size_t{240}, "fog color offset");
    RequireEqual(offsetof(FrameConstants, fogParams), std::size_t{256}, "fog parameters offset");
    RequireEqual(offsetof(FrameConstants, skyHorizonColor), std::size_t{272}, "sky horizon offset");
    RequireEqual(offsetof(FrameConstants, skyZenithColor), std::size_t{288}, "sky zenith offset");
    RequireEqual(offsetof(FrameConstants, skySunColor), std::size_t{304}, "sky sun color offset");
    RequireEqual(offsetof(FrameConstants, skySunDirection), std::size_t{320}, "sky sun direction offset");
    RequireEqual(offsetof(FrameConstants, skyRayForward), std::size_t{336}, "sky forward ray offset");
    RequireEqual(offsetof(FrameConstants, skyRayRight), std::size_t{352}, "sky right ray offset");
    RequireEqual(offsetof(FrameConstants, skyRayUp), std::size_t{368}, "sky up ray offset");
    RequireEqual(sizeof(ObjectConstants) % 16, std::size_t{0}, "constant buffers are multiples of 16 bytes");
    RequireEqual(sizeof(MaterialConstants) % 16, std::size_t{0}, "constant buffers are multiples of 16 bytes");
    RequireEqual(sizeof(FrameConstants) % 16, std::size_t{0}, "constant buffers are multiples of 16 bytes");
}

HOLLOW_TEST(Constants_ShaderSourceDeclaresTheSameLayout) {
    // The C++ structs and the HLSL cbuffers are written separately; this catches one side being
    // edited without the other (the GPU tests catch the rest).
    const auto read = [](const char* name) {
        const auto path = PathFromUtf8(kSourceDirectoryUtf8) / "Engine" / "Renderer" / "Shaders" / name;
        std::ifstream file(path, std::ios::binary);
        Require(file.good(), "cannot open shader source " + PathToUtf8(path));
        std::ostringstream text;
        text << file.rdbuf();
        return text.str();
    };
    const std::string vertex = read("ColoredVertex.hlsl");
    const std::string pixel = read("ColoredPixel.hlsl");
    const std::string lights = std::to_string(kMaxDirectionalLights);
    const auto require = [](const std::string& text, const std::string& needle, const char* file) {
        Require(text.find(needle) != std::string::npos,
            std::string(file) + " no longer contains '" + needle + "'");
    };
    require(vertex, "cbuffer ObjectData : register(b0)", "ColoredVertex.hlsl");
    require(vertex, "row_major float4x4 worldViewProjection;", "ColoredVertex.hlsl");
    require(vertex, "row_major float4x4 world;", "ColoredVertex.hlsl");
    require(vertex, "row_major float4x4 normalMatrix;", "ColoredVertex.hlsl");
    require(vertex, "float3 normal : NORMAL;", "ColoredVertex.hlsl");
    require(pixel, "cbuffer MaterialData : register(b1)", "ColoredPixel.hlsl");
    require(pixel, "cbuffer FrameData : register(b2)", "ColoredPixel.hlsl");
    require(pixel, "float4 lightDirection[" + lights + "];", "ColoredPixel.hlsl");
    require(pixel, "float4 lightColor[" + lights + "];", "ColoredPixel.hlsl");
    require(pixel, "for (int i = 0; i < " + lights + "; ++i)", "ColoredPixel.hlsl");
    // The shadow fields, in the order of the C++ struct (after lightColor).
    require(pixel, "row_major float4x4 shadowViewProjection;", "ColoredPixel.hlsl");
    require(pixel, "float4 shadowParams;", "ColoredPixel.hlsl");
    require(pixel, "float4 fogColor;", "ColoredPixel.hlsl");
    require(pixel, "float4 fogParams;", "ColoredPixel.hlsl");
    require(pixel, "Texture2D<float> shadowMap : register(t1);", "ColoredPixel.hlsl");
    require(pixel, "SamplerComparisonState shadowSampler : register(s1);", "ColoredPixel.hlsl");
    require(pixel, "shadowMap.SampleCmpLevelZero(", "ColoredPixel.hlsl");
    const std::string& text = pixel;
    Require(text.find("lightColor[4];") < text.find("shadowViewProjection;")
            && text.find("shadowViewProjection;") < text.find("float4 shadowParams;"),
        "ColoredPixel.hlsl declares the shadow fields after lightColor, in the order of FrameConstants");
    Require(text.find("float4 shadowParams;") < text.find("float4 fogColor;")
            && text.find("float4 fogColor;") < text.find("float4 fogParams;"),
        "ColoredPixel.hlsl declares fog fields after shadow settings, in the order of FrameConstants");
    const std::string sky = read("SkyPixel.hlsl");
    require(sky, "cbuffer FrameData : register(b2)", "SkyPixel.hlsl");
    const std::array<const char*, 15> fields{"float3 cameraPosition;", "float3 ambientColor;",
        "float4 lightDirection[4];", "float4 lightColor[4];", "row_major float4x4 shadowViewProjection;",
        "float4 shadowParams;", "float4 fogColor;", "float4 fogParams;", "float4 skyHorizonColor;",
        "float4 skyZenithColor;", "float4 skySunColor;", "float4 skySunDirection;",
        "float4 skyRayForward;", "float4 skyRayRight;", "float4 skyRayUp;"};
    std::size_t previous = 0;
    for (const char* field : fields) {
        require(pixel, field, "ColoredPixel.hlsl");
        require(sky, field, "SkyPixel.hlsl");
        const std::size_t position = sky.find(field);
        Require(position >= previous, "sky constant fields have the same order as FrameConstants");
        previous = position;
    }
    // The shadow VS read the world matrix from b0 / the instance stream and the light matrix from b3.
    const std::string shadowVertex = read("ShadowVertex.hlsl");
    const std::string shadowInstanced = read("ShadowInstancedVertex.hlsl");
    require(shadowVertex, "cbuffer ObjectData : register(b0)", "ShadowVertex.hlsl");
    require(shadowVertex, "cbuffer ShadowData : register(b3)", "ShadowVertex.hlsl");
    require(shadowVertex, "mul(mul(float4(input.position, 1.0f), world), lightViewProjection)", "ShadowVertex.hlsl");
    require(shadowInstanced, "cbuffer ShadowData : register(b3)", "ShadowInstancedVertex.hlsl");
    require(shadowInstanced, "input.instanceWorld), lightViewProjection)", "ShadowInstancedVertex.hlsl");
}

// ---------------------------------------------------------------------------------------------
// Normal matrix
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(NormalMatrix_IdentityAndRigidTransforms) {
    RequireMatrixNear(ComputeNormalMatrix(kIdentity), kIdentity, 0.0, "identity");

    // A pure rotation is its own inverse transpose; translation never matters.
    const XMMATRIX rotation = XMMatrixRotationRollPitchYaw(0.4f, -1.1f, 0.7f);
    const XMFLOAT4X4 rotationOnly = Store(rotation);
    const XMFLOAT4X4 rigid = Store(rotation * XMMatrixTranslation(5.0f, -6.0f, 7.0f));
    XMFLOAT4X4 expected = rotationOnly;
    expected.m[3][0] = expected.m[3][1] = expected.m[3][2] = 0.0f;
    RequireMatrixNear(ComputeNormalMatrix(rotationOnly), expected, 1e-6, "rotation");
    RequireMatrixNear(ComputeNormalMatrix(rigid), expected, 1e-6, "rotation with translation");
}

HOLLOW_TEST(NormalMatrix_UniformAndNonUniformScale) {
    const XMFLOAT4X4 uniform = ComputeNormalMatrix(Store(XMMatrixScaling(2.0f, 2.0f, 2.0f)));
    RequireNear(uniform.m[0][0], 0.5, 1e-7, "uniform scale 2 -> 1/2");
    RequireNear(uniform.m[1][1], 0.5, 1e-7, "uniform scale 2 -> 1/2");
    RequireNear(uniform.m[2][2], 0.5, 1e-7, "uniform scale 2 -> 1/2");
    RequireNear(uniform.m[3][3], 1.0, 0.0, "w stays 1");

    const XMFLOAT4X4 squashed = ComputeNormalMatrix(Store(XMMatrixScaling(1.0f, 0.25f, 1.0f)));
    RequireNear(squashed.m[0][0], 1.0, 1e-6, "x unchanged");
    RequireNear(squashed.m[1][1], 4.0, 1e-5, "squashing y by 4 stretches y normals by 4");
    RequireNear(squashed.m[2][2], 1.0, 1e-6, "z unchanged");
    RequireNear(squashed.m[0][1], 0.0, 0.0, "diagonal");

    // A 45-degree plane normal tilts toward the squashed axis, not away from it.
    const std::array<double, 3> normal{0.0, std::sqrt(0.5), -std::sqrt(0.5)};
    const std::array<double, 3> transformed = RowTimes(normal, squashed);
    const double length = Length3(transformed);
    RequireNear(transformed[1] / length, 0.9701425, 1e-6, "normal tilts toward +y");
    RequireNear(transformed[2] / length, -0.2425356, 1e-6, "normal tilts away from -z");
}

HOLLOW_TEST(NormalMatrix_KeepsNormalsPerpendicularForRandomAffineMatrices) {
    Lcg random(0x4E0A11u);
    for (int trial = 0; trial < 200; ++trial) {
        const XMMATRIX world = XMMatrixScaling(static_cast<float>(random.Range(0.2, 4.0)),
                                  static_cast<float>(random.Range(0.2, 4.0)), static_cast<float>(random.Range(0.2, 4.0)))
            * XMMatrixRotationRollPitchYaw(static_cast<float>(random.Range(-3.0, 3.0)),
                  static_cast<float>(random.Range(-3.0, 3.0)), static_cast<float>(random.Range(-3.0, 3.0)))
            * XMMatrixScaling(static_cast<float>(random.Range(0.5, 2.0)), static_cast<float>(random.Range(0.5, 2.0)),
                  static_cast<float>(random.Range(0.5, 2.0)))
            * XMMatrixTranslation(static_cast<float>(random.Range(-9.0, 9.0)), 1.0f, -2.0f);
        const XMFLOAT4X4 worldMatrix = Store(world);
        const XMFLOAT4X4 normalMatrix = ComputeNormalMatrix(worldMatrix);

        // An arbitrary surface: its normal n and two tangents t1, t2 with n.t = 0.
        std::array<double, 3> t1{random.Range(-1, 1), random.Range(-1, 1), random.Range(-1, 1)};
        std::array<double, 3> t2{random.Range(-1, 1), random.Range(-1, 1), random.Range(-1, 1)};
        const std::array<double, 3> n{t1[1] * t2[2] - t1[2] * t2[1], t1[2] * t2[0] - t1[0] * t2[2],
            t1[0] * t2[1] - t1[1] * t2[0]};
        if (Length3(n) < 0.05) {
            continue; // nearly parallel tangents
        }
        const auto worldNormal = RowTimes(n, normalMatrix);
        const auto worldT1 = RowTimes(t1, worldMatrix);
        const auto worldT2 = RowTimes(t2, worldMatrix);
        for (const auto& worldTangent : {worldT1, worldT2}) {
            const double cosine = Dot3(worldNormal, worldTangent) / (Length3(worldNormal) * Length3(worldTangent));
            RequireNear(cosine, 0.0, 2e-5, "world normal is perpendicular to the world tangent, trial "
                + std::to_string(trial));
        }
        // And it still points out of the same side of the surface: the transformed tangents keep
        // their winding (positive scales and rotations do not mirror), so their cross product has
        // to agree with the transformed normal.
        const std::array<double, 3> windingNormal{worldT1[1] * worldT2[2] - worldT1[2] * worldT2[1],
            worldT1[2] * worldT2[0] - worldT1[0] * worldT2[2], worldT1[0] * worldT2[1] - worldT1[1] * worldT2[0]};
        Require(Dot3(windingNormal, worldNormal) > 0.0, "normal keeps pointing out of the front face, trial "
            + std::to_string(trial));
    }
}

HOLLOW_TEST(NormalMatrix_UsesTheRowVectorConvention) {
    // A shear is neither symmetric nor orthogonal, so using the transposed matrix (the column-
    // vector convention) gives a visibly different, wrong result.
    XMFLOAT4X4 shear = kIdentity;
    shear.m[0][1] = 0.8f; // x' = x, y' = y + 0.8 x for the row vector (x, y, z) * M
    const XMFLOAT4X4 normalMatrix = ComputeNormalMatrix(shear);
    const std::array<double, 3> tangent{1.0, 0.0, 0.0};
    const std::array<double, 3> normal{0.0, 1.0, 0.0}; // perpendicular to the tangent
    const auto worldTangent = RowTimes(tangent, shear);           // (1, 0.8, 0)
    const auto worldNormal = RowTimes(normal, normalMatrix);      // must stay perpendicular
    RequireNear(Dot3(worldTangent, worldNormal), 0.0, 1e-6, "row-vector normal transform is perpendicular");
    const auto wrongNormal = TimesColumn(normalMatrix, normal);   // the transposed convention
    Require(std::abs(Dot3(worldTangent, wrongNormal)) > 0.1, "the column-vector reading would not be");
}

HOLLOW_TEST(NormalMatrix_MirroringReflectsNormals) {
    // Mirroring x (scale -1) must reflect the normal, not leave it pointing inward.
    const XMFLOAT4X4 normalMatrix = ComputeNormalMatrix(Store(XMMatrixScaling(-1.0f, 1.0f, 1.0f)));
    const auto mirrored = RowTimes({1.0, 0.0, 0.0}, normalMatrix);
    RequireNear(mirrored[0], -1.0, 1e-7, "+x normal becomes -x");
    RequireNear(mirrored[1], 0.0, 1e-7, "y unchanged");
}

HOLLOW_TEST(NormalMatrix_SingularAndNonFiniteMatricesGiveTheZeroMatrix) {
    const XMFLOAT4X4 zero{};
    RequireMatrixNear(ComputeNormalMatrix(Store(XMMatrixScaling(1.0f, 0.0f, 1.0f))), zero, 0.0, "zero y scale");
    RequireMatrixNear(ComputeNormalMatrix(Store(XMMatrixScaling(0.0f, 0.0f, 0.0f))), zero, 0.0, "zero scale");
    RequireMatrixNear(ComputeNormalMatrix(zero), zero, 0.0, "zero matrix");

    XMFLOAT4X4 rankTwo = kIdentity; // third row = first row + second row
    rankTwo.m[2][0] = 1.0f;
    rankTwo.m[2][1] = 1.0f;
    rankTwo.m[2][2] = 0.0f;
    RequireMatrixNear(ComputeNormalMatrix(rankTwo), zero, 0.0, "linearly dependent rows");

    for (const float bad : {kNaN, kInf, -kInf}) {
        XMFLOAT4X4 broken = kIdentity;
        broken.m[1][1] = bad;
        RequireMatrixNear(ComputeNormalMatrix(broken), zero, 0.0, "non-finite element");
    }
    // A scale so small that the inverse overflows a float: a clean zero matrix, not infinities.
    XMFLOAT4X4 tiny = kIdentity;
    tiny.m[0][0] = tiny.m[1][1] = tiny.m[2][2] = 1e-40f; // a denormal
    RequireMatrixNear(ComputeNormalMatrix(tiny), zero, 0.0, "inverse overflows float");
}

HOLLOW_TEST(NormalMatrix_ExtremeButInvertibleScalesStayAccurate) {
    const XMFLOAT4X4 flat = ComputeNormalMatrix(Store(XMMatrixScaling(1.0f, 1e-6f, 1.0f)));
    RequireNear(flat.m[1][1] / 1e6, 1.0, 1e-5, "a 1e-6 scale is still invertible");
    const XMFLOAT4X4 huge = ComputeNormalMatrix(Store(XMMatrixScaling(1e4f, 1e4f, 1e4f)));
    RequireNear(huge.m[0][0] * 1e4, 1.0, 1e-5, "a 1e4 scale inverts to 1e-4");
    XMFLOAT4X4 small = kIdentity;
    small.m[0][0] = small.m[1][1] = small.m[2][2] = 1e-30f;
    RequireNear(ComputeNormalMatrix(small).m[1][1] / 1e30, 1.0, 1e-5, "a 1e-30 scale inverts to 1e30");
}

// ---------------------------------------------------------------------------------------------
// Camera position
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(CameraPosition_FromViewMatrices) {
    const auto identity = RequireValue(CameraPositionFromView(kIdentity));
    RequireNear(identity.x, 0.0, 0.0, "identity x");
    RequireNear(identity.y, 0.0, 0.0, "identity y");
    RequireNear(identity.z, 0.0, 0.0, "identity z");

    // A view that only translates the world by -c puts the camera at c.
    const auto translated = RequireValue(CameraPositionFromView(Store(XMMatrixTranslation(-3.0f, 2.0f, -5.0f))));
    RequireNear(translated.x, 3.0, 1e-6, "translated x");
    RequireNear(translated.y, -2.0, 1e-6, "translated y");
    RequireNear(translated.z, 5.0, 1e-6, "translated z");

    // Every camera the engine can build: its view matrix must give back its position.
    Lcg random(0xCA3E4Au);
    for (int trial = 0; trial < 100; ++trial) {
        const XMFLOAT3 position{static_cast<float>(random.Range(-50, 50)), static_cast<float>(random.Range(-50, 50)),
            static_cast<float>(random.Range(-50, 50))};
        const Camera camera(position, static_cast<float>(random.Range(-3.0, 3.0)),
            static_cast<float>(random.Range(-1.4, 1.4)));
        const auto derived = RequireValue(CameraPositionFromView(Store(camera.View())));
        RequireNear(derived.x, position.x, 5e-4, "camera x, trial " + std::to_string(trial));
        RequireNear(derived.y, position.y, 5e-4, "camera y, trial " + std::to_string(trial));
        RequireNear(derived.z, position.z, 5e-4, "camera z, trial " + std::to_string(trial));
    }
}

HOLLOW_TEST(CameraPosition_RejectsBrokenViewMatrices) {
    RequireError(CameraPositionFromView(XMFLOAT4X4{}), ErrorCode::InvalidArgument, "not invertible");
    XMFLOAT4X4 nan = kIdentity;
    nan.m[2][1] = kNaN;
    RequireError(CameraPositionFromView(nan), ErrorCode::InvalidArgument, "non-finite");
    XMFLOAT4X4 inf = kIdentity;
    inf.m[3][0] = kInf;
    RequireError(CameraPositionFromView(inf), ErrorCode::InvalidArgument, "non-finite");
    XMFLOAT4X4 flattened = kIdentity;
    flattened.m[1][1] = 0.0f;
    RequireError(CameraPositionFromView(flattened), ErrorCode::InvalidArgument, "not invertible");
}

// ---------------------------------------------------------------------------------------------
// Packing of the per-frame constants
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(FrameConstants_DefaultLightingIsUnlit) {
    const FrameConstants constants = RequireValue(BuildFrameConstants(FrameLighting{}, kIdentity));
    RequireNear(constants.ambientColor.x, 1.0, 0.0, "white ambient");
    RequireNear(constants.ambientColor.y, 1.0, 0.0, "white ambient");
    RequireNear(constants.ambientColor.z, 1.0, 0.0, "white ambient");
    for (std::size_t i = 0; i < kMaxDirectionalLights; ++i) {
        RequireNear(constants.lightColor[i].x + constants.lightColor[i].y + constants.lightColor[i].z, 0.0, 0.0,
            "no light color " + std::to_string(i));
        RequireNear(constants.lightDirection[i].x + constants.lightDirection[i].y + constants.lightDirection[i].z,
            0.0, 0.0, "no light direction " + std::to_string(i));
    }
}

HOLLOW_TEST(FrameConstants_LightDirectionIsNormalizedAndPointsTowardTheLight) {
    // A light travelling straight down lights the surface from above: the shader needs +Y.
    auto constants = RequireValue(BuildFrameConstants(OneLight({{0.0f, -2.0f, 0.0f}, {1, 1, 1}, 1.0f}), kIdentity));
    RequireNear(constants.lightDirection[0].x, 0.0, 1e-7, "x");
    RequireNear(constants.lightDirection[0].y, 1.0, 1e-7, "y");
    RequireNear(constants.lightDirection[0].z, 0.0, 1e-7, "z");

    constants = RequireValue(BuildFrameConstants(OneLight({{3.0f, 4.0f, 0.0f}, {1, 1, 1}, 1.0f}), kIdentity));
    RequireNear(constants.lightDirection[0].x, -0.6, 1e-7, "(3,4,0) travelling -> toward the light (-0.6,-0.8,0)");
    RequireNear(constants.lightDirection[0].y, -0.8, 1e-7, "y");
    RequireNear(constants.lightDirection[0].w, 0.0, 0.0, "w unused");

    // Huge and tiny directions normalize without overflow or underflow.
    constants = RequireValue(BuildFrameConstants(OneLight({{1e30f, 0.0f, 1e30f}, {1, 1, 1}, 1.0f}), kIdentity));
    RequireNear(constants.lightDirection[0].x, -std::sqrt(0.5), 1e-6, "huge direction");
    constants = RequireValue(BuildFrameConstants(OneLight({{0.0f, 0.0f, 1e-30f}, {1, 1, 1}, 1.0f}), kIdentity));
    RequireNear(constants.lightDirection[0].z, -1.0, 1e-6, "tiny direction");
}

HOLLOW_TEST(FrameConstants_ColorsAreDecodedFromSrgbAndScaledByIntensity) {
    FrameLighting lighting;
    lighting.ambientColor = {0.5f, 1.0f, 0.0f};
    lighting.ambientIntensity = 0.5f;
    lighting.directionalLights[0] = {{0, -1, 0}, {0.5f, 0.25f, 1.0f}, 2.0f};
    lighting.directionalLightCount = 1;
    const FrameConstants constants = RequireValue(BuildFrameConstants(lighting, kIdentity));
    const double half = SrgbToLinear(0.5f);
    RequireNear(half, 0.2140411, 1e-6, "sRGB 0.5 is 21.4 % linear");
    RequireNear(constants.ambientColor.x, half * 0.5, 1e-7, "ambient r");
    RequireNear(constants.ambientColor.y, 0.5, 1e-7, "ambient g");
    RequireNear(constants.ambientColor.z, 0.0, 0.0, "ambient b");
    RequireNear(constants.lightColor[0].x, half * 2.0, 1e-6, "light r");
    RequireNear(constants.lightColor[0].y, SrgbToLinear(0.25f) * 2.0, 1e-6, "light g");
    RequireNear(constants.lightColor[0].z, 2.0, 0.0, "light b (white decodes to exactly 1)");
}

HOLLOW_TEST(FrameConstants_UnusedLightsAreZeroedAndIgnored) {
    FrameLighting lighting = OneLight({{0, -1, 0}, {1, 1, 1}, 1.0f});
    // Entries beyond the count may hold anything, even invalid values; they must not be read.
    lighting.directionalLights[1] = {{kNaN, 0.0f, 0.0f}, {kNaN, 1, 1}, -5.0f};
    lighting.directionalLights[3] = {{0.0f, 0.0f, 0.0f}, {1, 1, 1}, kInf};
    const FrameConstants constants = RequireValue(BuildFrameConstants(lighting, kIdentity));
    for (std::size_t i = 1; i < kMaxDirectionalLights; ++i) {
        RequireNear(constants.lightColor[i].x, 0.0, 0.0, "unused light color " + std::to_string(i));
        RequireNear(constants.lightDirection[i].y, 0.0, 0.0, "unused light direction " + std::to_string(i));
    }
    RequireNear(constants.lightColor[0].x, 1.0, 0.0, "the used light");
}

HOLLOW_TEST(FrameConstants_CarryTheCameraPositionOfTheView) {
    const FrameConstants constants = RequireValue(BuildFrameConstants(FrameLighting{},
        Store(XMMatrixTranslation(-1.0f, -2.0f, -3.0f))));
    RequireNear(constants.cameraPosition.x, 1.0, 1e-6, "x");
    RequireNear(constants.cameraPosition.y, 2.0, 1e-6, "y");
    RequireNear(constants.cameraPosition.z, 3.0, 1e-6, "z");
}

// ---------------------------------------------------------------------------------------------
// Validation
// ---------------------------------------------------------------------------------------------

HOLLOW_TEST(Validation_AcceptsTheLimits) {
    FrameLighting full;
    full.ambientIntensity = kMaxLightIntensity;
    full.directionalLightCount = static_cast<std::uint32_t>(kMaxDirectionalLights);
    for (auto& light : full.directionalLights) {
        light = {{0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}, kMaxLightIntensity};
    }
    RequireOk(ValidateLighting(full));
    RequireOk(ValidateLighting(FrameLighting{}));
    RequireOk(ValidateSpecular({0.0f, kMinShininess}));
    RequireOk(ValidateSpecular({kMaxSpecularIntensity, kMaxShininess}));
    RequireOk(ValidateSpecular({}));
}

HOLLOW_TEST(Validation_RejectsInvalidLights) {
    const auto reject = [](const FrameLighting& lighting, const char* needle, const char* what) {
        RequireError(BuildFrameConstants(lighting, kIdentity), ErrorCode::InvalidArgument, needle);
        const Result<void> direct = ValidateLighting(lighting);
        Require(!direct.HasValue(), std::string(what) + " must fail ValidateLighting too");
    };
    reject(OneLight({{0, 0, 0}, {1, 1, 1}, 1.0f}), "direction", "zero direction");
    reject(OneLight({{kNaN, 0, 0}, {1, 1, 1}, 1.0f}), "direction", "NaN direction");
    reject(OneLight({{0, kInf, 0}, {1, 1, 1}, 1.0f}), "direction", "infinite direction");
    reject(OneLight({{0, -1, 0}, {-0.1f, 1, 1}, 1.0f}), "color", "negative color");
    reject(OneLight({{0, -1, 0}, {1, kNaN, 1}, 1.0f}), "color", "NaN color");
    reject(OneLight({{0, -1, 0}, {1, 1, 1}, -1.0f}), "intensity", "negative intensity");
    reject(OneLight({{0, -1, 0}, {1, 1, 1}, kNaN}), "intensity", "NaN intensity");
    reject(OneLight({{0, -1, 0}, {1, 1, 1}, kMaxLightIntensity * 2.0f}), "intensity", "huge intensity");

    FrameLighting tooMany;
    tooMany.directionalLightCount = static_cast<std::uint32_t>(kMaxDirectionalLights) + 1;
    reject(tooMany, "At most 4", "five lights");

    FrameLighting badAmbient;
    badAmbient.ambientColor = {1.0f, kNaN, 1.0f};
    reject(badAmbient, "Ambient", "NaN ambient color");
    badAmbient = FrameLighting{};
    badAmbient.ambientIntensity = -0.5f;
    reject(badAmbient, "Ambient", "negative ambient intensity");
}

HOLLOW_TEST(Validation_NamesTheOffendingLight) {
    FrameLighting lighting;
    lighting.directionalLightCount = 3;
    lighting.directionalLights[0] = {{0, -1, 0}, {1, 1, 1}, 1.0f};
    lighting.directionalLights[1] = {{0, -1, 0}, {1, 1, 1}, 1.0f};
    lighting.directionalLights[2] = {{0, 0, 0}, {1, 1, 1}, 1.0f};
    RequireError(BuildFrameConstants(lighting, kIdentity), ErrorCode::InvalidArgument, "Directional light 2");
}

HOLLOW_TEST(Validation_RejectsInvalidSpecularParameters) {
    const auto reject = [](SpecularParams specular, const char* needle) {
        const Result<void> result = ValidateSpecular(specular);
        Require(!result.HasValue(), "must be rejected");
        RequireEqual(result.GetError().code, ErrorCode::InvalidArgument, "error code");
        Require(result.GetError().message.find(needle) != std::string::npos,
            "message mentions " + std::string(needle) + ": " + result.GetError().message);
    };
    reject({-0.1f, 32.0f}, "Specular intensity");
    reject({kNaN, 32.0f}, "Specular intensity");
    reject({kInf, 32.0f}, "Specular intensity");
    reject({kMaxSpecularIntensity * 2.0f, 32.0f}, "Specular intensity");
    reject({0.5f, 0.5f}, "Shininess");
    reject({0.5f, 0.0f}, "Shininess");
    reject({0.5f, -4.0f}, "Shininess");
    reject({0.5f, kNaN}, "Shininess");
    reject({0.5f, kMaxShininess * 2.0f}, "Shininess");
}

// ---------------------------------------------------------------------------------------------
// Directional shadow map: the light-space transform and the per-frame shadow constants
// ---------------------------------------------------------------------------------------------

namespace {

constexpr float kAspect = 16.0f / 9.0f;
constexpr float kFov = XM_PI / 3.0f;
constexpr float kNear = 0.1f;
constexpr float kFar = 100.0f;
constexpr std::uint32_t kRes = kShadowMapResolution;

FrameMatrices CameraFrame(const XMFLOAT3& eye, const XMFLOAT3& target) {
    FrameMatrices frame;
    XMStoreFloat4x4(&frame.view, XMMatrixLookAtLH(XMLoadFloat3(&eye), XMLoadFloat3(&target), XMVectorSet(0, 1, 0, 0)));
    XMStoreFloat4x4(&frame.projection, XMMatrixPerspectiveFovLH(kFov, kAspect, kNear, kFar));
    return frame;
}

// A point of the view frustum at `distance` along the view axis, `x` and `y` in [-1, 1] across the view.
XMFLOAT3 FrustumPoint(const FrameMatrices& frame, float distance, float x, float y) {
    const XMMATRIX inverseView = XMMatrixInverse(nullptr, XMLoadFloat4x4(&frame.view));
    const float halfHeight = distance * std::tan(kFov * 0.5f);
    const XMVECTOR viewPoint = XMVectorSet(x * halfHeight * kAspect, y * halfHeight, distance, 1.0f);
    XMFLOAT3 world;
    XMStoreFloat3(&world, XMVector3TransformCoord(viewPoint, inverseView));
    return world;
}

XMFLOAT3 ToShadowSpace(const DirectionalShadowTransform& transform, const XMFLOAT3& world) {
    XMFLOAT3 result;
    XMStoreFloat3(&result, XMVector3TransformCoord(XMLoadFloat3(&world), XMLoadFloat4x4(&transform.viewProjection)));
    return result;
}

// The whole frustum slice [near, maxDistance] (its corners, edge midpoints and axis) must land inside the shadow map:
// x and y in [-1, 1], z in [0, 1].
void RequireSliceInsideTheMap(const FrameMatrices& frame, const DirectionalShadowTransform& transform, float maxDistance,
        const std::string& label) {
    for (const float distance : {kNear, 5.0f, 20.0f, maxDistance}) {
        for (const float x : {-1.0f, 0.0f, 1.0f}) {
            for (const float y : {-1.0f, 0.0f, 1.0f}) {
                const XMFLOAT3 p = ToShadowSpace(transform, FrustumPoint(frame, distance, x, y));
                const std::string where = " (" + label + ", distance " + std::to_string(distance) + ", x " + std::to_string(x)
                    + ", y " + std::to_string(y) + ")";
                Require(p.x >= -1.0f - 1e-4f && p.x <= 1.0f + 1e-4f, "x inside the map" + where);
                Require(p.y >= -1.0f - 1e-4f && p.y <= 1.0f + 1e-4f, "y inside the map" + where);
                Require(p.z >= -1e-4f && p.z <= 1.0f + 1e-4f, "depth inside the range" + where);
            }
        }
    }
}

} // namespace

HOLLOW_TEST(ShadowMatrix_CoversTheFrustumSliceAndRotatesWithTheCamera) {
    // Looking along +X and tilted down, then along -Z: in every pose the whole slice [near, maxDistance] must
    // land inside the shadow map (x and y in [-1, 1], z in [0, 1]), including the corners of the far plane.
    const XMFLOAT3 light{0.45f, -0.8f, 0.4f};
    for (const auto& pose : {std::pair{XMFLOAT3{2, 3, -4}, XMFLOAT3{12, 1, -3}}, std::pair{XMFLOAT3{-7, 2, 5}, XMFLOAT3{-7, 1, -20}},
             std::pair{XMFLOAT3{0, 30, 0}, XMFLOAT3{3, 0, 4}}}) {
        const FrameMatrices frame = CameraFrame(pose.first, pose.second);
        const DirectionalShadowTransform transform = RequireValue(BuildDirectionalShadowMatrix(light, frame, 40.0f, kRes));
        RequireSliceInsideTheMap(frame, transform, 40.0f, "eye " + std::to_string(pose.first.x) + "," + std::to_string(pose.first.y));
    }
}

HOLLOW_TEST(ShadowMatrix_DepthIsLinearAlongTheLightAndNearestToTheLightIsZero) {
    const XMFLOAT3 light{0.45f, -0.8f, 0.4f};
    const FrameMatrices frame = CameraFrame({2, 3, -4}, {12, 1, -3});
    const DirectionalShadowTransform transform = RequireValue(BuildDirectionalShadowMatrix(light, frame, 40.0f, kRes));
    const XMVECTOR direction = XMVector3Normalize(XMLoadFloat3(&light));
    const XMFLOAT3 origin = FrustumPoint(frame, 15.0f, 0.2f, -0.3f);
    const XMFLOAT3 base = ToShadowSpace(transform, origin);
    for (const float travel : {1.0f, 3.5f, -2.0f, 10.0f}) {
        XMFLOAT3 moved;
        XMStoreFloat3(&moved, XMLoadFloat3(&origin) + direction * travel);
        const XMFLOAT3 p = ToShadowSpace(transform, moved);
        RequireNear(p.x, base.x, 1e-4, "moving along the light does not change x");
        RequireNear(p.y, base.y, 1e-4, "or y");
        RequireNear(p.z - base.z, travel / transform.depthRange, 1e-5, "depth grows linearly in the direction the light travels");
    }
    // A caster one sphere radius toward the light from the center of the slice is still inside the depth range.
    const double radius = transform.texelWorldSize * kRes * 0.5;
    RequireNear(transform.depthRange, 3.0 * radius, 1e-3, "the depth range is three radii: the sphere plus one radius for casters");
}

HOLLOW_TEST(ShadowMatrix_TexelSizeFollowsTheFrustumSliceNotTheCameraPose) {
    const XMFLOAT3 light{0.2f, -1.0f, 0.1f};
    // fov 60 degrees, aspect 16:9: t = (aspect * tan30)^2 + tan30^2. With maxDistance 40 (< far plane) the
    // bounding sphere of the slice is centered on the slice's far plane, and its radius is the distance from
    // there to a corner of that plane: 40 * sqrt(t).
    const double tanHalf = std::tan(kFov * 0.5);
    const double t = tanHalf * tanHalf * (kAspect * kAspect + 1.0);
    // (padded by 2 / resolution so that snapping the center to a texel cannot push the slice out of the map)
    const double padding = 1.0 + 2.0 / kRes;
    const double expectedRadius = 40.0 * std::sqrt(t) * padding;
    double texel = 0.0;
    for (const auto& pose : {std::pair{XMFLOAT3{0, 2, 0}, XMFLOAT3{0, 2, 10}}, std::pair{XMFLOAT3{50, 9, -3}, XMFLOAT3{40, 0, 3}},
             std::pair{XMFLOAT3{-3, 40, 8}, XMFLOAT3{-3, 0, 12}}}) { // (not straight down: the look-at up vector would be degenerate)
        const DirectionalShadowTransform transform = RequireValue(
            BuildDirectionalShadowMatrix(light, CameraFrame(pose.first, pose.second), 40.0f, kRes));
        RequireNear(transform.texelWorldSize * kRes * 0.5, expectedRadius, 1e-3, "the radius is the one of the frustum slice");
        if (texel != 0.0) {
            RequireNear(transform.texelWorldSize, texel, 0.0, "and does not change with the camera pose (no shimmering)");
        }
        texel = transform.texelWorldSize;
    }
    // A shorter maxDistance gives a smaller sphere, hence sharper shadows.
    const DirectionalShadowTransform closer = RequireValue(BuildDirectionalShadowMatrix(light, CameraFrame({0, 2, 0}, {0, 2, 10}), 10.0f, kRes));
    Require(closer.texelWorldSize < texel * 0.3, "a 10 unit shadow distance is much sharper than a 40 unit one");
    // Beyond the far plane the far plane limits the slice (the far plane is recovered from a float matrix
    // entry, so allow its rounding).
    const DirectionalShadowTransform capped = RequireValue(BuildDirectionalShadowMatrix(light, CameraFrame({0, 2, 0}, {0, 2, 10}), 5000.0f, kRes));
    RequireNear(capped.texelWorldSize * kRes * 0.5, kFar * std::sqrt(t) * padding, 0.1, "the far plane caps the distance");
}

HOLLOW_TEST(ShadowMatrix_SnapsToWholeTexelsSoShadowsDoNotShimmerWhileTheCameraMoves) {
    const XMFLOAT3 light{0.45f, -0.8f, 0.4f};
    const XMFLOAT3 probe{3.3f, 0.0f, 7.1f};
    XMFLOAT3 first{};
    double texelWorld = 0.0;
    for (int step = 0; step <= 60; ++step) {
        // Slide the camera 0.13 texel at a time, then turn it a little: the map may only move in whole texels.
        const float shift = static_cast<float>(step) * 0.13f;
        const FrameMatrices frame = CameraFrame({1.0f + shift * 0.05f, 2.0f, -3.0f + shift * 0.02f}, {5.0f, 1.0f, 6.0f});
        const DirectionalShadowTransform transform = RequireValue(BuildDirectionalShadowMatrix(light, frame, 40.0f, kRes));
        texelWorld = transform.texelWorldSize;
        const XMFLOAT3 p = ToShadowSpace(transform, probe);
        if (step == 0) {
            first = p;
            continue;
        }
        // Position of the probe inside the map in texels (x, y): its change must be a whole number of texels.
        const double dx = (static_cast<double>(p.x) - first.x) * kRes * 0.5;
        const double dy = (static_cast<double>(p.y) - first.y) * kRes * 0.5;
        // The camera also changes where the sphere is centered, which only ever moves the map by whole texels.
        RequireNear(dx, std::round(dx), 2e-2, "x moves in whole texels (step " + std::to_string(step) + ")");
        RequireNear(dy, std::round(dy), 2e-2, "y moves in whole texels (step " + std::to_string(step) + ")");
    }
    Require(texelWorld > 0.0, "the texel size is positive");
}

HOLLOW_TEST(ShadowMatrix_HandlesLightsPointingStraightDownOrUpAndRejectsBadInput) {
    const FrameMatrices frame = CameraFrame({0, 5, -5}, {0, 0, 5});
    for (const XMFLOAT3 light : {XMFLOAT3{0, -1, 0}, XMFLOAT3{0, 1, 0}, XMFLOAT3{1e-4f, -1, 0}, XMFLOAT3{1, 0, 0}, XMFLOAT3{0, 0, -3}}) {
        const DirectionalShadowTransform transform = RequireValue(BuildDirectionalShadowMatrix(light, frame, 40.0f, kRes));
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 4; ++c) {
                Require(std::isfinite(transform.viewProjection.m[r][c]), "finite matrix for a light along an axis");
            }
        }
        // Finite is not enough (a degenerate light basis gives a finite, useless matrix): it must still cover the view.
        RequireSliceInsideTheMap(frame, transform, 40.0f, "light " + std::to_string(light.x) + "," + std::to_string(light.y) + "," + std::to_string(light.z));

        // ... and it must not collapse anything: two directions perpendicular to the light (and to each other) keep
        // their length, scaled by 1 / radius, and stay perpendicular on the map.
        const XMVECTOR l = XMVector3Normalize(XMLoadFloat3(&light));
        const XMVECTOR helper = std::abs(XMVectorGetY(l)) > 0.9f ? XMVectorSet(1, 0, 0, 0) : XMVectorSet(0, 1, 0, 0);
        const XMVECTOR a = XMVector3Normalize(XMVector3Cross(l, helper));
        const XMVECTOR b = XMVector3Cross(l, a);
        const XMFLOAT3 origin{2.0f, 3.0f, 4.0f};
        const auto shifted = [&](const XMVECTOR& direction) {
            XMFLOAT3 moved;
            XMStoreFloat3(&moved, XMLoadFloat3(&origin) + direction * 5.0f);
            const XMFLOAT3 p0 = ToShadowSpace(transform, origin);
            const XMFLOAT3 p1 = ToShadowSpace(transform, moved);
            return std::array<double, 2>{static_cast<double>(p1.x) - p0.x, static_cast<double>(p1.y) - p0.y};
        };
        const double radius = transform.texelWorldSize * kRes * 0.5;
        const auto da = shifted(a);
        const auto db = shifted(b);
        RequireNear(std::hypot(da[0], da[1]), 5.0 / radius, 1e-4, "a length of 5 across the light keeps its scale on the map");
        RequireNear(std::hypot(db[0], db[1]), 5.0 / radius, 1e-4, "also in the other direction across the light");
        RequireNear(da[0] * db[0] + da[1] * db[1], 0.0, 1e-6, "and the two stay perpendicular");
    }
    const XMFLOAT3 down{0, -1, 0};
    RequireError(BuildDirectionalShadowMatrix({0, 0, 0}, frame, 40.0f, kRes), ErrorCode::InvalidArgument, "light direction");
    RequireError(BuildDirectionalShadowMatrix({kNaN, -1, 0}, frame, 40.0f, kRes), ErrorCode::InvalidArgument, "light direction");
    RequireError(BuildDirectionalShadowMatrix(down, frame, 0.0f, kRes), ErrorCode::InvalidArgument, "maximum distance");
    RequireError(BuildDirectionalShadowMatrix(down, frame, -5.0f, kRes), ErrorCode::InvalidArgument, "maximum distance");
    RequireError(BuildDirectionalShadowMatrix(down, frame, kNaN, kRes), ErrorCode::InvalidArgument, "maximum distance");
    RequireError(BuildDirectionalShadowMatrix(down, frame, 0.05f, kRes), ErrorCode::InvalidArgument, "near plane");
    RequireError(BuildDirectionalShadowMatrix(down, frame, 40.0f, 8), ErrorCode::InvalidArgument, "too small");

    FrameMatrices bad = frame;
    bad.view.m[2][1] = kNaN;
    RequireError(BuildDirectionalShadowMatrix(down, bad, 40.0f, kRes), ErrorCode::InvalidArgument, "view");
    bad = frame;
    bad.view = XMFLOAT4X4{}; // all zero: not invertible
    RequireError(BuildDirectionalShadowMatrix(down, bad, 40.0f, kRes), ErrorCode::InvalidArgument, "Directional shadow");
    bad = frame;
    XMStoreFloat4x4(&bad.projection, XMMatrixOrthographicLH(20.0f, 12.0f, 0.1f, 50.0f));
    RequireError(BuildDirectionalShadowMatrix(down, bad, 40.0f, kRes), ErrorCode::InvalidArgument, "perspective");
    bad = FrameMatrices{}; // identity projection
    RequireError(BuildDirectionalShadowMatrix(down, bad, 40.0f, kRes), ErrorCode::InvalidArgument, "perspective");
    bad = frame;
    bad.projection.m[2][0] = 0.3f; // an off-center projection is not supported
    RequireError(BuildDirectionalShadowMatrix(down, bad, 40.0f, kRes), ErrorCode::InvalidArgument, "perspective");
    // Every entry that makes a matrix a left-handed perspective projection is checked on its own.
    const auto rejectProjection = [&](int row, int column, float value, const char* what) {
        FrameMatrices broken = frame;
        broken.projection.m[row][column] = value;
        RequireError(BuildDirectionalShadowMatrix(down, broken, 40.0f, kRes), ErrorCode::InvalidArgument, what);
    };
    rejectProjection(3, 3, 0.5f, "perspective");   // m44 must be 0 (an orthographic projection has 1)
    rejectProjection(2, 3, 0.0f, "perspective");   // m34 must be 1 (the perspective divide)
    rejectProjection(2, 3, -1.0f, "perspective");  // ... not -1 (right-handed)
    rejectProjection(0, 0, -1.0f, "perspective");  // mirrored horizontally
    rejectProjection(1, 1, 0.0f, "perspective");   // no vertical field of view
    rejectProjection(2, 2, -1.0f, "perspective");  // no depth range
    rejectProjection(3, 2, 0.0f, "usable near");   // m43 = 0: a near plane at zero
}

HOLLOW_TEST(ShadowConstants_AreFilledFromTheFirstLightOnlyWhenShadowsAreEnabled) {
    const FrameMatrices frame = CameraFrame({0, 5, -5}, {0, 0, 5});
    FrameLighting lighting;
    lighting.directionalLights[0] = DirectionalLight{{0.45f, -0.8f, 0.4f}, {1, 1, 1}, 1.0f};
    lighting.directionalLights[1] = DirectionalLight{{-0.6f, -0.3f, -0.7f}, {1, 1, 1}, 0.3f};
    lighting.directionalLightCount = 2;

    FrameConstants constants = RequireValue(BuildFrameConstants(lighting, frame.view));
    RequireEqual(constants.shadowParams.x, 0.0f, "BuildFrameConstants alone never enables shadows");
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            RequireEqual(constants.shadowViewProjection.m[r][c], 0.0f, "and leaves the shadow matrix zero");
        }
    }

    Require(!ApplyDirectionalShadow(constants, frame, lighting), "disabled by default");
    RequireEqual(constants.shadowParams.x, 0.0f, "disabled: no shadow map is read");

    // Values that are not the defaults (50 and 0.05), so that ignoring a setting cannot go unnoticed.
    lighting.shadow.enabled = true;
    lighting.shadow.maxDistance = 25.0f;
    lighting.shadow.depthBias = 0.4f;
    Require(ApplyDirectionalShadow(constants, frame, lighting), "enabled with a light and a perspective projection");
    const DirectionalShadowTransform expected = RequireValue(
        BuildDirectionalShadowMatrix(lighting.directionalLights[0].direction, frame, 25.0f, kShadowMapResolution));
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            RequireEqual(constants.shadowViewProjection.m[r][c], expected.viewProjection.m[r][c],
                "the matrix is the one fitted for light 0 (element " + std::to_string(r) + "," + std::to_string(c) + ")");
        }
    }
    RequireEqual(constants.shadowParams.x, 1.0f, "the pixel shader is told to sample the map");
    RequireNear(constants.shadowParams.y, 0.4 / expected.depthRange, 1e-9, "the bias is given in depth units");
    RequireNear(constants.shadowParams.z, expected.texelWorldSize, 0.0, "the texel size in world units");
    RequireNear(constants.shadowParams.w, 1.0 / kShadowMapResolution, 0.0, "and in UV units");
    const DirectionalShadowTransform atDefault = RequireValue(
        BuildDirectionalShadowMatrix(lighting.directionalLights[0].direction, frame, 50.0f, kShadowMapResolution));
    Require(atDefault.texelWorldSize > expected.texelWorldSize * 1.5f, "the distance setting is the one used (25, not 50)");

    // The second light would give another matrix: the shadow is cast by light 0 only.
    const DirectionalShadowTransform other = RequireValue(
        BuildDirectionalShadowMatrix(lighting.directionalLights[1].direction, frame, 25.0f, kShadowMapResolution));
    Require(std::memcmp(&other.viewProjection, &expected.viewProjection, sizeof(XMFLOAT4X4)) != 0, "light 1 has a different transform");
}

HOLLOW_TEST(ShadowMatrix_AcceptsEveryLightDirectionTheLightingAccepts) {
    // ValidateLighting accepts any finite, non-zero direction and BuildFrameConstants normalizes it in double;
    // the shadow transform must agree, for tiny and for huge vectors alike.
    const FrameMatrices frame = CameraFrame({0, 5, -5}, {0, 0, 5});
    const DirectionalShadowTransform unit = RequireValue(BuildDirectionalShadowMatrix({0.45f, -0.8f, 0.4f}, frame, 40.0f, kRes));
    for (const float scale : {1.0e-30f, 1.0e-7f, 1.0e19f, 1.0e30f}) {
        const XMFLOAT3 scaled{0.45f * scale, -0.8f * scale, 0.4f * scale};
        FrameLighting lighting;
        lighting.directionalLights[0] = DirectionalLight{scaled, {1, 1, 1}, 1.0f};
        lighting.directionalLightCount = 1;
        RequireOk(ValidateLighting(lighting));
        const DirectionalShadowTransform transform = RequireValue(BuildDirectionalShadowMatrix(scaled, frame, 40.0f, kRes));
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 4; ++c) {
                RequireNear(transform.viewProjection.m[r][c], unit.viewProjection.m[r][c], 1e-5,
                    "the direction scaled by " + std::to_string(scale) + " gives the transform of the unit direction");
            }
        }
    }
}

HOLLOW_TEST(ShadowMatrix_ExtremeFiniteCamerasAreRefusedWithAnError) {
    // Far from the origin the float bounds of the light volume collapse; a microscopic slice too. DirectXMath would
    // assert on such bounds in a Debug build, so the function must refuse them itself (this test would abort).
    const XMFLOAT3 light{0.45f, -0.8f, 0.4f};
    // (At 1e9 the camera position itself can no longer be recovered from the float view matrix: refused earlier.)
    RequireError(BuildDirectionalShadowMatrix(light, CameraFrame({1.0e9f, 5.0f, 1.0e9f}, {1.0e9f + 10.0f, 0.0f, 1.0e9f + 10.0f}), 40.0f, kRes),
        ErrorCode::InvalidArgument, "Directional shadow");
    FrameMatrices tiny = CameraFrame({1000.0f, 5.0f, 1000.0f}, {1010.0f, 0.0f, 1010.0f});
    XMStoreFloat4x4(&tiny.projection, XMMatrixPerspectiveFovLH(kFov, kAspect, 1.0e-6f, 100.0f));
    RequireError(BuildDirectionalShadowMatrix(light, tiny, 1.0e-5f, kRes), ErrorCode::InvalidArgument, "cannot be represented");
    // The frame-level wrapper falls back to no shadows instead.
    FrameLighting lighting;
    lighting.directionalLights[0] = DirectionalLight{light, {1, 1, 1}, 1.0f};
    lighting.directionalLightCount = 1;
    lighting.shadow.enabled = true;
    lighting.shadow.maxDistance = 1.0e-5f;
    FrameConstants constants = RequireValue(BuildFrameConstants(lighting, tiny.view));
    Require(!ApplyDirectionalShadow(constants, tiny, lighting), "no shadow for an unrepresentable volume");
}

HOLLOW_TEST(ShadowMatrix_ANarrowFieldOfViewCentersTheSphereInsideTheSlice) {
    // With a narrow field of view (20 degrees, square) the bounding sphere's centre lies between the near and the
    // far plane of the slice (not clamped to the far plane as for 60 degrees at 16:9). The slice must still fit.
    FrameMatrices frame = CameraFrame({2, 3, -4}, {12, 1, -3});
    const float fov = XM_PI / 9.0f;
    XMStoreFloat4x4(&frame.projection, XMMatrixPerspectiveFovLH(fov, 1.0f, kNear, kFar));
    const DirectionalShadowTransform transform = RequireValue(BuildDirectionalShadowMatrix({0.45f, -0.8f, 0.4f}, frame, 40.0f, kRes));
    const double tanHalf = std::tan(fov * 0.5);
    const double t = 2.0 * tanHalf * tanHalf;
    const double centre = 0.5 * (1.0 + t) * (40.0 + kNear);
    Require(centre < 40.0, "precondition: the centre is not clamped");
    const double expectedRadius = std::sqrt(40.0 * 40.0 * t + (40.0 - centre) * (40.0 - centre)) * (1.0 + 2.0 / kRes);
    RequireNear(transform.texelWorldSize * kRes * 0.5, expectedRadius, 1e-3, "the radius of the unclamped sphere");
    const XMMATRIX inverseView = XMMatrixInverse(nullptr, XMLoadFloat4x4(&frame.view));
    for (const float distance : {kNear, 10.0f, 25.0f, 40.0f}) {
        for (const float x : {-1.0f, 1.0f}) {
            for (const float y : {-1.0f, 1.0f}) {
                const float half = distance * static_cast<float>(tanHalf);
                XMFLOAT3 world;
                XMStoreFloat3(&world, XMVector3TransformCoord(XMVectorSet(x * half, y * half, distance, 1.0f), inverseView));
                const XMFLOAT3 p = ToShadowSpace(transform, world);
                Require(std::abs(p.x) <= 1.0f + 1e-4f && std::abs(p.y) <= 1.0f + 1e-4f && p.z >= -1e-4f && p.z <= 1.0f + 1e-4f,
                    "corner at distance " + std::to_string(distance) + " inside the map");
            }
        }
    }
}

HOLLOW_TEST(ShadowConstants_FallBackToNoShadowsDeterministically) {
    const FrameMatrices frame = CameraFrame({0, 5, -5}, {0, 0, 5});
    FrameLighting lighting;
    lighting.directionalLights[0] = DirectionalLight{{0, -1, 0}, {1, 1, 1}, 1.0f};
    lighting.directionalLightCount = 1;
    lighting.shadow.enabled = true;

    FrameConstants constants = RequireValue(BuildFrameConstants(lighting, frame.view));
    constants.shadowParams = {9, 9, 9, 9}; // garbage must be cleared, not kept
    constants.shadowViewProjection.m[0][0] = 5.0f;
    FrameLighting noLight = lighting;
    noLight.directionalLightCount = 0;
    Require(!ApplyDirectionalShadow(constants, frame, noLight), "no light, no shadow");
    RequireEqual(constants.shadowParams.x + constants.shadowParams.y + constants.shadowParams.z + constants.shadowParams.w, 0.0f,
        "the parameters are zero");
    RequireEqual(constants.shadowViewProjection.m[0][0], 0.0f, "and so is the matrix");

    FrameMatrices orthographic = frame;
    XMStoreFloat4x4(&orthographic.projection, XMMatrixOrthographicLH(20.0f, 12.0f, 0.1f, 50.0f));
    constants.shadowParams = {9, 9, 9, 9};
    Require(!ApplyDirectionalShadow(constants, orthographic, lighting), "an orthographic projection cannot be fitted: no shadow");
    RequireEqual(constants.shadowParams.x, 0.0f, "the frame is lit without shadows");

    // And the fallback is the same every time.
    FrameConstants again = RequireValue(BuildFrameConstants(lighting, frame.view));
    Require(!ApplyDirectionalShadow(again, orthographic, lighting), "same input, same answer");
    Require(std::memcmp(&again.shadowParams, &constants.shadowParams, sizeof(XMFLOAT4)) == 0, "bit for bit");
}

HOLLOW_TEST(Validation_ShadowSettingsAreCheckedOnlyWhenShadowsAreEnabled) {
    FrameLighting lighting;
    lighting.directionalLights[0] = DirectionalLight{{0, -1, 0}, {1, 1, 1}, 1.0f};
    lighting.directionalLightCount = 1;
    lighting.shadow.maxDistance = kNaN;
    lighting.shadow.depthBias = -3.0f;
    RequireOk(ValidateLighting(lighting)); // not enabled: the numbers are not read

    lighting.shadow.enabled = true;
    const auto reject = [&](float distance, float bias, const char* what) {
        FrameLighting copy = lighting;
        copy.shadow.maxDistance = distance;
        copy.shadow.depthBias = bias;
        RequireError(ValidateLighting(copy), ErrorCode::InvalidArgument, what);
    };
    reject(kNaN, 0.05f, "Shadow maximum distance");
    reject(0.0f, 0.05f, "Shadow maximum distance");
    reject(-1.0f, 0.05f, "Shadow maximum distance");
    reject(kInf, 0.05f, "Shadow maximum distance");
    reject(kMaxShadowDistance * 2.0f, 0.05f, "Shadow maximum distance");
    reject(50.0f, -0.01f, "Shadow depth bias");
    reject(50.0f, kNaN, "Shadow depth bias");
    reject(50.0f, kMaxShadowDepthBias * 2.0f, "Shadow depth bias");
    lighting.shadow.maxDistance = kMaxShadowDistance;
    lighting.shadow.depthBias = 0.0f;
    RequireOk(ValidateLighting(lighting)); // both limits are inclusive
    lighting.shadow.depthBias = kMaxShadowDepthBias;
    RequireOk(ValidateLighting(lighting));
}

HOLLOW_TEST(Validation_FrameMatricesMustBeFinite) {
    FrameMatrices frame;
    RequireOk(ValidateFrameMatrices(frame));
    frame.projection.m[1][1] = kNaN;
    RequireError(ValidateFrameMatrices(frame), ErrorCode::InvalidArgument, "projection");
    frame = FrameMatrices{};
    frame.view.m[3][2] = kInf;
    RequireError(ValidateFrameMatrices(frame), ErrorCode::InvalidArgument, "view");
}

int main(int argc, char** argv) {
    return hollow::test::RunAll("HollowLightingMathTests", argc, argv);
}
