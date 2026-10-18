// Conventions: row-major matrices and row vectors (DirectXMath), so every transform is
// mul(vector, matrix) and the CPU matrices are uploaded as they are, without a transpose.
// The layout of this cbuffer mirrors ObjectConstants in Engine/Renderer/ShaderConstants.h.

cbuffer ObjectData : register(b0)
{
    row_major float4x4 worldViewProjection;
    row_major float4x4 world;
    // Inverse transpose of the upper-left 3x3 of `world` (zero if the world matrix is singular).
    row_major float4x4 normalMatrix;
};

struct VertexInput
{
    float3 position : POSITION;
    float4 color : COLOR0;
    float2 uv : TEXCOORD0;
    float3 normal : NORMAL;
};

struct VertexOutput
{
    float4 position : SV_POSITION;
    float4 color : COLOR0;
    float2 uv : TEXCOORD0;
    float3 worldPosition : TEXCOORD1;
    float3 worldNormal : TEXCOORD2;
};

VertexOutput main(VertexInput input)
{
    VertexOutput output;
    float4 localPosition = float4(input.position, 1.0f);
    output.position = mul(localPosition, worldViewProjection);
    output.color = input.color;
    output.uv = input.uv;
    output.worldPosition = mul(localPosition, world).xyz;
    // n * normalMatrix written out row by row: normalMatrix[r] is row r, whatever the packing.
    // The result is deliberately not normalized here; the pixel shader normalizes the
    // interpolated vector (and recognizes a zero/non-finite one).
    output.worldNormal = input.normal.x * normalMatrix[0].xyz
        + input.normal.y * normalMatrix[1].xyz
        + input.normal.z * normalMatrix[2].xyz;
    return output;
}
