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
#include <fstream>
#include <limits>
#include <sstream>
#include <string>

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
    RequireEqual(sizeof(MaterialConstants), std::size_t{32}, "b1 size");
    RequireEqual(offsetof(MaterialConstants, specularIntensity), std::size_t{16}, "specular offset");
    RequireEqual(offsetof(MaterialConstants, shininess), std::size_t{20}, "shininess offset");
    RequireEqual(sizeof(FrameConstants), std::size_t{160}, "b2 size");
    RequireEqual(offsetof(FrameConstants, ambientColor), std::size_t{16}, "ambient offset");
    RequireEqual(offsetof(FrameConstants, lightDirection), std::size_t{32}, "light direction offset");
    RequireEqual(offsetof(FrameConstants, lightColor), std::size_t{96}, "light color offset");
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
