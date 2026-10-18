// Colors authored in code (vertex colors, material base colors) are sRGB-encoded display values.
// sRGB textures are decoded to linear light by the sampler (*_SRGB texture formats). The shader
// works in linear light and re-encodes to sRGB for the UNORM back buffer, so unlit output
// reproduces the authored colors exactly while texture filtering stays physically correct.

Texture2D albedoTexture : register(t0);
SamplerState albedoSampler : register(s0);

cbuffer MaterialData : register(b1)
{
    float4 baseColor;
};

struct PixelInput
{
    float4 position : SV_POSITION;
    float4 color : COLOR0;
    float2 uv : TEXCOORD0;
};

float3 SrgbToLinear(float3 encoded)
{
    float3 c = saturate(encoded);
    float3 low = c / 12.92f;
    float3 high = pow(abs((c + 0.055f) / 1.055f), 2.4f);
    return lerp(high, low, step(c, 0.04045f));
}

float3 LinearToSrgb(float3 linearColor)
{
    float3 c = saturate(linearColor);
    float3 low = c * 12.92f;
    float3 high = 1.055f * pow(abs(c), 1.0f / 2.4f) - 0.055f;
    return lerp(high, low, step(c, 0.0031308f));
}

float4 main(PixelInput input) : SV_TARGET
{
    float4 sampled = albedoTexture.Sample(albedoSampler, input.uv);
    float3 albedo = SrgbToLinear(input.color.rgb) * SrgbToLinear(baseColor.rgb) * sampled.rgb;
    float alpha = input.color.a * baseColor.a * sampled.a;
    return float4(LinearToSrgb(albedo), alpha);
}
