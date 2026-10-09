Texture2D albedoTexture : register(t0);
SamplerState albedoSampler : register(s0);

cbuffer MaterialData : register(b1)
{
    float4 baseColor;
    float hasTexture;
};

struct PixelInput
{
    float4 position : SV_POSITION;
    float4 color : COLOR0;
    float2 uv : TEXCOORD0;
};

float4 main(PixelInput input) : SV_TARGET
{
    float4 fallback = input.color * baseColor;
    float4 sampled = albedoTexture.Sample(albedoSampler, input.uv);
    return lerp(fallback, sampled * baseColor, saturate(hasTexture));
}
