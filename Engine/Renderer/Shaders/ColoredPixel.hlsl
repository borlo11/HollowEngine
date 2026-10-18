// Colors authored in code (vertex colors, material base colors, light colors) are sRGB-encoded
// display values. sRGB textures are decoded to linear light by the sampler (*_SRGB texture
// formats). The shader lights in linear light and re-encodes to sRGB for the UNORM back buffer,
// so a surface lit by "white ambient 1, no lights" reproduces the authored colors exactly while
// texture filtering and lighting stay physically meaningful.
//
// Lighting: albedo * (ambient + sum diffuse) + sum specular, see Engine/Renderer/Lighting.h for
// the formulas and conventions. The cbuffer layouts mirror MaterialConstants and FrameConstants
// in Engine/Renderer/ShaderConstants.h.

Texture2D albedoTexture : register(t0);
SamplerState albedoSampler : register(s0);

cbuffer MaterialData : register(b1)
{
    float4 baseColor;           // sRGB
    float specularIntensity;
    float shininess;
    float2 materialPadding;
};

cbuffer FrameData : register(b2)
{
    float3 cameraPosition;      // world space
    float framePadding0;
    float3 ambientColor;        // linear light, intensity already applied
    float framePadding1;
    float4 lightDirection[4];   // xyz: unit vector from the surface toward the light
    float4 lightColor[4];       // xyz: linear light color * intensity (zero for unused lights)
};

struct PixelInput
{
    float4 position : SV_POSITION;
    float4 color : COLOR0;
    float2 uv : TEXCOORD0;
    float3 worldPosition : TEXCOORD1;
    float3 worldNormal : TEXCOORD2;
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

// Normalizes `value`, or returns `fallback` when its length is zero, huge, infinite or NaN
// (every comparison with NaN is false, so a NaN vector takes the fallback too). A selection, not
// arithmetic: a NaN in the unused branch cannot leak into the result.
float3 SafeNormalize(float3 value, float3 fallback)
{
    float lengthSquared = dot(value, value);
    bool usable = lengthSquared > 1.0e-30f && lengthSquared < 1.0e30f;
    return usable ? value * rsqrt(lengthSquared) : fallback;
}

float4 main(PixelInput input) : SV_TARGET
{
    // Texture sampling and screen-space derivatives stay out of any flow control.
    float4 sampled = albedoTexture.Sample(albedoSampler, input.uv);
    float3 positionDx = ddx(input.worldPosition);
    float3 positionDy = ddy(input.worldPosition);

    float3 albedo = SrgbToLinear(input.color.rgb) * SrgbToLinear(baseColor.rgb) * sampled.rgb;
    float alpha = input.color.a * baseColor.a * sampled.a;

    // Geometric (flat) normal of the triangle being rasterized, toward the viewer for a front
    // face: derivatives follow the screen axes (x right, y down), and cross(dP/dx, dP/dy) of a
    // clockwise-wound front face points out of the surface in this left-handed world. It stands in
    // for a vertex normal that is missing (zero) or broken (NaN/infinite). A degenerate triangle
    // yields the zero vector, which simply receives no diffuse or specular light.
    float3 geometricNormal = SafeNormalize(cross(positionDx, positionDy), float3(0.0f, 0.0f, 0.0f));
    float3 normal = SafeNormalize(input.worldNormal, geometricNormal);
    float3 toCamera = SafeNormalize(cameraPosition - input.worldPosition, float3(0.0f, 0.0f, -1.0f));

    float3 diffuse = float3(0.0f, 0.0f, 0.0f);
    float3 specular = float3(0.0f, 0.0f, 0.0f);
    [unroll]
    for (int i = 0; i < 4; ++i)
    {
        float3 toLight = lightDirection[i].xyz;
        float3 radiance = lightColor[i].xyz;
        float nDotL = saturate(dot(normal, toLight));
        float3 halfVector = SafeNormalize(toLight + toCamera, float3(0.0f, 0.0f, 0.0f));
        float nDotH = saturate(dot(normal, halfVector));
        // abs() only documents that the base is not negative (and keeps FXC from warning X3571).
        float highlight = nDotL > 0.0f ? pow(abs(nDotH), shininess) : 0.0f;
        diffuse += radiance * nDotL;
        specular += radiance * (specularIntensity * highlight);
    }

    float3 lit = albedo * (ambientColor + diffuse) + specular;
    return float4(LinearToSrgb(lit), alpha);
}
