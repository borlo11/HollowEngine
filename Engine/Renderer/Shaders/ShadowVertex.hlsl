// Depth-only vertex shader of the directional shadow pass for one draw: the object's world matrix comes
// from the same per-draw constant buffer as the color pass (b0), the light's view-projection matrix from
// b3. Row-major matrices and row vectors, like every other shader of the renderer. There is no pixel
// shader in the shadow pass: only the depth is written.

cbuffer ObjectData : register(b0)
{
    row_major float4x4 worldViewProjection;   // not used here (the camera's matrix)
    row_major float4x4 world;
    row_major float4x4 normalMatrix;          // not used here
};

cbuffer ShadowData : register(b3)
{
    row_major float4x4 lightViewProjection;
};

struct VertexInput
{
    float3 position : POSITION;
    float4 color : COLOR0;
    float2 uv : TEXCOORD0;
    float3 normal : NORMAL;
};

struct ShadowOutput {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    float alpha : COLOR0;
};

ShadowOutput main(VertexInput input)
{
    ShadowOutput output;
    output.position = mul(mul(float4(input.position, 1.0f), world), lightViewProjection);
    output.uv = input.uv;
    output.alpha = input.color.a;
    return output;
}
