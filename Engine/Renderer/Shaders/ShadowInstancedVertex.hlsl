// Depth-only vertex shader of the directional shadow pass for an instanced batch: the world matrix of each
// instance comes from the per-instance vertex stream (the same buffer and layout the color pass uses,
// INSTANCE_WORLD), the light's view-projection matrix from b3. The per-instance camera matrices of the
// stream are declared only so that the input layout matches the color pass; they are not used.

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
    row_major float4x4 instanceWorldViewProjection : INSTANCE_WVP;
    row_major float4x4 instanceWorld : INSTANCE_WORLD;
    row_major float4x4 instanceNormalMatrix : INSTANCE_NORMAL;
};

struct ShadowOutput {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    float alpha : COLOR0;
};

ShadowOutput main(VertexInput input)
{
    ShadowOutput output;
    output.position = mul(mul(float4(input.position, 1.0f), input.instanceWorld), lightViewProjection);
    output.uv = input.uv;
    output.alpha = input.color.a;
    return output;
}
