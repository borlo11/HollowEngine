cbuffer RenderTransform : register(b0)
{
    row_major float4x4 worldViewProjection;
};

cbuffer MaterialData : register(b1)
{
    float4 baseColor;
    float hasTexture;
};

struct VertexInput
{
    float3 position : POSITION;
    float4 color : COLOR0;
    float2 uv : TEXCOORD0;
};

struct VertexOutput
{
    float4 position : SV_POSITION;
    float4 color : COLOR0;
    float2 uv : TEXCOORD0;
};

VertexOutput main(VertexInput input)
{
    VertexOutput output;
    output.position = mul(float4(input.position, 1.0f), worldViewProjection);
    output.color = input.color;
    output.uv = input.uv;
    return output;
}
