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
Texture2D normalTexture : register(t2);
SamplerState albedoSampler : register(s0);

cbuffer MaterialData : register(b1)
{
    float4 baseColor;           // sRGB
    float specularIntensity;
    float shininess;
    float normalEnabled;
    float normalStrength;
    float4 surfaceParams;
    float4 uvVelocity;
};

cbuffer FrameData : register(b2)
{
    float3 cameraPosition;      // world space
    float frameTimeSeconds;
    float3 ambientColor;        // linear light, intensity already applied
    float framePadding1;
    float4 lightDirection[4];   // xyz: unit vector from the surface toward the light
    float4 lightColor[4];       // xyz: linear light color * intensity (zero for unused lights)
    row_major float4x4 shadowViewProjection;   // world -> shadow map clip space of light 0 (orthographic)
    float4 shadowParams;        // x: 1 = sample the shadow map; y: depth bias; z: texel size in world units;
                                // w: texel size in UV units
    float4 fogColor;            // RGB: linear fog color, w unused
    float4 fogParams;           // x: enabled, y: start distance, z: reciprocal range, w unused
    float4 skyHorizonColor;     // shared b2 layout; used by SkyPixel.hlsl only
    float4 skyZenithColor;
    float4 skySunColor;
    float4 skySunDirection;
    float4 skyRayForward;
    float4 skyRayRight;
    float4 skyRayUp;
    float4 hemisphereSky;
    float4 hemisphereGround;
};
cbuffer PbrData : register(b4) { float pbrEnabled; float metallic; float roughness; float ambientOcclusion; };

// Directional shadow map of light 0, written by the shadow pass of the same frame (depth only). Bound only
// when shadowParams.x is 1; otherwise nothing is bound to t1 and the map is never read.
Texture2D<float> shadowMap : register(t1);
SamplerComparisonState shadowSampler : register(s1);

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

// Build a tangent frame from the actual UV parameterization, so imported/procedural meshes need
// no extra vertex attributes. Rescaling both derivative pairs avoids division by a tiny UV area
// and overflow at extreme tiling/world scales. A singular or nearly collinear parameterization
// has no meaningful tangent direction and leaves the original normal untouched.
float3 ApplyNormalMap(float3 normal, float3 positionDx, float3 positionDy,
        float2 uv, float2 uvDx, float2 uvDy, float3 encodedNormal)
{
    float uvScale = max(max(abs(uvDx.x), abs(uvDx.y)), max(abs(uvDy.x), abs(uvDy.y)));
    float positionScale = max(max(max(abs(positionDx.x), abs(positionDx.y)), abs(positionDx.z)),
        max(max(abs(positionDy.x), abs(positionDy.y)), abs(positionDy.z)));
    bool usable = uvScale > 1.0e-30f && uvScale < 1.0e30f
        && positionScale > 1.0e-30f && positionScale < 1.0e30f
        && dot(normal, normal) > 0.5f;
    float3 result = normal;
    if (usable)
    {
        float2 dx = uvDx / uvScale;
        float2 dy = uvDy / uvScale;
        float determinant = dx.x * dy.y - dx.y * dy.x;
        // ddx/ddy subtract interpolated float UVs. Near a singular frame their rounding
        // noise can exceed the true determinant, especially when the UV origin is large
        // compared with a one-pixel step. Bound that noise before accepting its sign as
        // a tangent frame; an absolute determinant epsilon alone is not sufficient.
        // Extremely offset/undersampled UVs can lose their parameter directions in
        // float interpolation; conservatively keep geometric lighting in that case.
        float uvMagnitude = max(max(abs(uv.x), abs(uv.y)), uvScale);
        float derivativeError = (8.0f * 1.192092896e-7f) * (uvMagnitude / uvScale);
        float determinantTolerance = max(1.0e-5f, derivativeError);
        if (abs(determinant) > determinantTolerance)
        {
            float3 px = positionDx / positionScale;
            float3 py = positionDy / positionScale;
            // The determinant's magnitude cancels during normalization; its sign is necessary
            // for mirrors. Independently derive V to recover the frame handedness.
            float orientation = determinant < 0.0f ? -1.0f : 1.0f;
            float3 tangent = (px * dy.y - py * dx.y) * orientation;
            float3 sourceBitangent = (py * dx.x - px * dy.x) * orientation;
            tangent = SafeNormalize(tangent - normal * dot(normal, tangent), float3(0.0f, 0.0f, 0.0f));
            float3 bitangent = cross(normal, tangent);
            float handedness = dot(bitangent, sourceBitangent);
            if (abs(handedness) > 1.0e-10f && abs(handedness) < 1.0e30f)
            {
                bitangent *= handedness < 0.0f ? -1.0f : 1.0f;
                float3 mapped = encodedNormal * 2.0f - 1.0f;
                // Equivalent to XY * strength, but stays safe near FLT_MAX as well. Zero is
                // handled by the disabled branch in main.
                float inverseScale = 1.0f / max(normalStrength, 1.0f);
                mapped.xy *= normalStrength * inverseScale;
                mapped.z *= inverseScale;
                mapped = SafeNormalize(mapped, float3(0.0f, 0.0f, 1.0f));
                result = SafeNormalize(tangent * mapped.x + bitangent * mapped.y + normal * mapped.z, normal);
            }
        }
    }
    return result;
}

// Fraction of light 0 that reaches the surface point: 1 = fully lit, 0 = fully in shadow. The lookup point
// is pushed off the surface along its normal (more at grazing angles, where self-shadowing is worst) and a
// small constant bias is subtracted from the receiver depth; the comparison is a 3x3 percentage-closer
// filter whose taps use the sampler's bilinear comparison, so the penumbra is a ramp about three texels wide.
// Points outside the shadow map, or beyond its depth range, are lit.
float ShadowVisibility(float3 worldPosition, float3 normal, float nDotL)
{
    float visibility = 1.0f;
    if (shadowParams.x >= 0.5f)
    {
        float3 lookup = worldPosition + normal * (shadowParams.z * 1.5f * (1.0f - nDotL));
        float4 clip = mul(float4(lookup, 1.0f), shadowViewProjection);
        // Orthographic projection: w is 1, no perspective divide.
        float2 uv = float2(clip.x * 0.5f + 0.5f, 0.5f - clip.y * 0.5f);
        float depth = clip.z - shadowParams.y;
        bool insideMap = all(uv >= 0.0f) && all(uv <= 1.0f) && clip.z >= 0.0f && clip.z <= 1.0f;
        if (insideMap)
        {
            float sum = 0.0f;
            [unroll] for (int y = -1; y <= 1; ++y)
            {
                [unroll] for (int x = -1; x <= 1; ++x)
                {
                    sum += shadowMap.SampleCmpLevelZero(shadowSampler, uv + float2(x, y) * shadowParams.w, depth);
                }
            }
            visibility = sum / 9.0f;
        }
    }
    return visibility;
}

float4 main(PixelInput input, bool frontFace : SV_IsFrontFace) : SV_TARGET
{
    // Texture sampling and screen-space derivatives stay out of any flow control.
    float2 animatedUv = input.uv;
    if (any(uvVelocity.xy != 0)) animatedUv += uvVelocity.xy * frameTimeSeconds;
    float4 sampled = albedoTexture.Sample(albedoSampler, animatedUv);
    float3 positionDx = ddx(input.worldPosition);
    float3 positionDy = ddy(input.worldPosition);
    float2 uvDx = ddx(input.uv);
    float2 uvDy = ddy(input.uv);

    float3 albedo = SrgbToLinear(input.color.rgb) * SrgbToLinear(baseColor.rgb) * sampled.rgb;
    float alpha = input.color.a * baseColor.a * sampled.a;
    if (surfaceParams.x > 0) clip(alpha - surfaceParams.x);

    // Geometric (flat) normal of the triangle being rasterized, toward the viewer for a front
    // face: derivatives follow the screen axes (x right, y down), and cross(dP/dx, dP/dy) of a
    // clockwise-wound front face points out of the surface in this left-handed world. It stands in
    // for a vertex normal that is missing (zero) or broken (NaN/infinite). A degenerate triangle
    // yields the zero vector, which simply receives no diffuse or specular light.
    float3 geometricNormal = SafeNormalize(cross(positionDx, positionDy), float3(0.0f, 0.0f, 0.0f));
    float3 normal = SafeNormalize(input.worldNormal, geometricNormal);
    // Response effects need the authored/geometric orientation, not the two-sided
    // lighting normal (which is deliberately flipped for back faces).
    float3 responseNormal = normal;
    float responseMode = floor(surfaceParams.w);
    float responseStrength = saturate(frac(surfaceParams.w) * 10.0f);
    // Authored foliage (mode 4) carries crown normals in its vertices: a leaf card seen from
    // behind still belongs to the same side of the crown, so its normal is not flipped.
    bool authoredFoliage = responseMode == 4.0f;
    if (surfaceParams.y > 0.5f && !frontFace && !authoredFoliage) normal = -normal;
    float3 surfaceNormal = normal;
    // Uniform material branch: the disabled path preserves the old normal exactly. Explicit
    // gradients keep sampling valid even if the compiler lowers the enabled path to flow control.
    [branch]
    if (normalEnabled >= 0.5f && normalStrength > 0.0f)
    {
        float3 encodedNormal = normalTexture.SampleGrad(albedoSampler, animatedUv, uvDx, uvDy).rgb;
        normal = ApplyNormalMap(normal, positionDx, positionDy, input.uv, uvDx, uvDy, encodedNormal);
    }
    float3 toCamera = SafeNormalize(cameraPosition - input.worldPosition, float3(0.0f, 0.0f, -1.0f));

    float3 diffuse = float3(0.0f, 0.0f, 0.0f);
    float3 specular = float3(0.0f, 0.0f, 0.0f);
    // Light 0 is the one that casts shadows; only its direct (diffuse and specular) light is attenuated,
    // never the ambient term or the other lights.
    // Receiver bias follows the actual surface, so small normal-map bumps cannot move its shadow
    // lookup or alter geometry-only shadow casting.
    float shadowVisibility = ShadowVisibility(input.worldPosition, surfaceNormal,
        saturate(dot(surfaceNormal, lightDirection[0].xyz)));
    [unroll]
    for (int i = 0; i < 4; ++i)
    {
        float3 toLight = lightDirection[i].xyz;
        float3 radiance = lightColor[i].xyz;
        // Foliage light wraps around the soft crown instead of ending at its terminator.
        float nDotL = authoredFoliage ? saturate((dot(normal, toLight) + 0.5f) / 1.5f) : saturate(dot(normal, toLight));
        float3 halfVector = SafeNormalize(toLight + toCamera, float3(0.0f, 0.0f, 0.0f));
        float nDotH = saturate(dot(normal, halfVector));
        // abs() only documents that the base is not negative (and keeps FXC from warning X3571).
        float highlight = nDotL > 0.0f ? pow(abs(nDotH), shininess) : 0.0f;
        if (pbrEnabled >= 0.5f) {
            float a = max(roughness * roughness, 0.0025f);
            float nDotV = saturate(dot(normal, toCamera));
            float d = a / max(3.14159265f * pow((nDotH*nDotH)*(a-1.0f)+1.0f, 2.0f), 1e-5f);
            float g = (2*nDotL/(nDotL+sqrt(a+(1-a)*nDotL*nDotL))) * (2*nDotV/(nDotV+sqrt(a+(1-a)*nDotV*nDotV)));
            float f = lerp(0.04f, 1.0f, metallic);
            highlight = d*g*f/max(4*nDotL*nDotV, 1e-4f);
        }
        float visibility = (i == 0) ? shadowVisibility : 1.0f;
        diffuse += radiance * nDotL * visibility;
        specular += radiance * (specularIntensity * highlight) * visibility;
    }

    float3 ambient = ambientColor;
    if (hemisphereSky.w > 0.5f) {
        ambient = lerp(hemisphereGround.rgb, hemisphereSky.rgb, saturate(normal.y * 0.5f + 0.5f));
    }
    if (pbrEnabled >= 0.5f) ambient *= ambientOcclusion;
    float3 lit = albedo * (ambient + diffuse) + specular;
    // surfaceParams.z is the authored/legacy waterReflection value, while the
    // packed fractional component is the final response strength.  In mode 1
    // the latter owns the response; do not multiply both values (which would
    // turn legacy .8 into .64 and explicit .78/.78 into .6084).
    if (responseMode == 1.0f && (surfaceParams.z > 0 || responseStrength > 0)) {
        float3 reflected = reflect(-toCamera, normal);
        float3 sky = hemisphereSky.w > 0.5f ? hemisphereSky.rgb : ambientColor;
        if (skyHorizonColor.w > 0.5f) {
            sky = lerp(skyHorizonColor.rgb, skyZenithColor.rgb, pow(abs(saturate(reflected.y)), 0.65f));
        }
        float fresnel = 0.02f + 0.98f * pow(abs(1.0f - saturate(dot(normal, toCamera))), 5.0f);
        float breakup = 0.90f + 0.10f * sin(dot(input.worldPosition.xz, float2(1.7f, 2.3f)));
        // z is an ABI-preserving opt-in control. Keep the legacy single-frequency response
        // bit-identical at zero; professional water adds only cheap world-space arithmetic.
        if (uvVelocity.z > 0.0f) {
            float multi = 0.5f + 0.5f * (
                0.55f * sin(dot(input.worldPosition.xz, float2(0.71f, 1.13f))) +
                0.30f * sin(dot(input.worldPosition.xz, float2(-1.41f, 0.47f)) + 1.7f) +
                0.15f * sin(dot(input.worldPosition.xz, float2(2.37f, -0.83f)) - 0.9f));
            breakup = lerp(breakup, saturate(0.88f + 0.16f * multi), saturate(uvVelocity.z));
        }
        lit = lerp(lit, sky * breakup, saturate(max(responseStrength, .01f) * fresnel));
    } else if (responseMode == 2.0f && surfaceParams.x > 0.0f) {
        float backlight = saturate(dot(-toCamera, responseNormal)) * (1.0f - saturate(dot(responseNormal, lightDirection[0].xyz)));
        lit += albedo * float3(0.20f, 0.32f, 0.16f) * (backlight * responseStrength);
    } else if (responseMode == 3.0f) {
        // Glazing: two thin dielectric surfaces (F0 about .06) reflect a procedural environment -
        // the sky above the horizon, the darker street and facades below it - and the sun highlight.
        // With alpha blending the base alpha is the pane's own opacity (tint and grime); what is
        // neither reflected nor absorbed is the scene behind the glass.
        float3 reflected = reflect(-toCamera, normal);
        float3 sky = hemisphereSky.w > 0.5f ? hemisphereSky.rgb : ambientColor;
        if (skyHorizonColor.w > 0.5f) {
            sky = lerp(skyHorizonColor.rgb, skyZenithColor.rgb, pow(abs(saturate(reflected.y)), 0.65f));
        }
        float3 below = (hemisphereSky.w > 0.5f ? hemisphereGround.rgb : ambientColor) * 0.42f;
        float3 environment = lerp(below, sky, saturate(reflected.y * 6.0f + 0.35f));
        float fresnel = 0.06f + 0.94f * pow(abs(1.0f - saturate(dot(normal, toCamera))), 5.0f);
        fresnel = saturate(fresnel * max(responseStrength, 0.01f) / 0.85f);
        float opacity = saturate(alpha);
        float coverage = 1.0f - (1.0f - fresnel) * (1.0f - opacity);
        float3 pane = albedo * (ambient + diffuse) * opacity * (1.0f - fresnel);
        lit = (environment * fresnel + pane + specular) / max(coverage, 1.0e-3f);
        alpha = saturate(coverage + dot(specular, float3(0.299f, 0.587f, 0.114f)));
    } else if (authoredFoliage) {
        // Thin leaves transmit part of the sun: strongest when the viewer looks toward the light
        // through the crown, on the crown side facing away from it, and shadowed like direct light.
        float3 toSun = lightDirection[0].xyz;
        float through = pow(saturate(dot(-toCamera, toSun)), 3.0f);
        float away = saturate(0.5f - 0.5f * dot(normal, toSun));
        lit += albedo * float3(1.10f, 1.20f, 0.55f) * lightColor[0].xyz
            * (shadowVisibility * away * (0.25f + 0.75f * through) * responseStrength);
    }
    if (fogParams.x >= 0.5f)
    {
        // Radial distance avoids a visible shift in atmospheric depth when the camera turns.
        // The ramp has zero slope at both ends; scattering blends in linear light before sRGB encoding.
        float amount = saturate((length(input.worldPosition - cameraPosition) - fogParams.y) * fogParams.z);
        amount = amount * amount * (3.0f - 2.0f * amount);
        lit = lerp(lit, fogColor.rgb, amount);
    }
    return float4(LinearToSrgb(lit), alpha);
}
