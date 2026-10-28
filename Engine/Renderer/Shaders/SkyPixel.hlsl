// Procedural outdoor atmosphere. Uses the same b2 layout as ColoredPixel.hlsl; the
// fullscreen vertex shader is shared bytecode, while its resources are independent.
cbuffer FrameData : register(b2)
{
    float3 cameraPosition;
    float framePadding0;
    float3 ambientColor;
    float framePadding1;
    float4 lightDirection[4];
    float4 lightColor[4];
    row_major float4x4 shadowViewProjection;
    float4 shadowParams;
    float4 fogColor;
    float4 fogParams;
    float4 skyHorizonColor;
    float4 skyZenithColor;
    float4 skySunColor;
    float4 skySunDirection;
    float4 skyRayForward;
    float4 skyRayRight;
    float4 skyRayUp;
    float4 hemisphereSky;
    float4 hemisphereGround;
};

float3 LinearToSrgb(float3 color)
{
    float3 c = saturate(color);
    float3 low = c * 12.92f;
    float3 high = 1.055f * pow(abs(c), 1.0f / 2.4f) - 0.055f;
    return lerp(high, low, step(c, 0.0031308f));
}

float4 main(float4 position : SV_POSITION, float2 uv : TEXCOORD0) : SV_TARGET
{
    float2 ndc = uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f);
    float3 ray = normalize(skyRayForward.xyz + ndc.x * skyRayRight.xyz + ndc.y * skyRayUp.xyz);
    // Below the horizon the atmosphere holds the horizon color, matching distant fog.
    float height = pow(abs(saturate(ray.y)), 0.65f);
    float3 color = lerp(skyHorizonColor.rgb, skyZenithColor.rgb, height);

    // The sun is visible only above the world horizon. The broad low-amplitude aureole
    // gives soft late-afternoon warmth without turning the complete sky orange.
    if (skySunDirection.y > 0.0f)
    {
        float towardSun = saturate(dot(ray, skySunDirection.xyz));
        float radius = 1.0f - skySunDirection.w;
        float disc = smoothstep(1.0f - radius * 1.4f, 1.0f - radius * 0.8f, towardSun);
        float glow = 0.15f * pow(abs(towardSun), 24.0f) + 0.02f * pow(abs(towardSun), 4.0f);
        color += skySunColor.rgb * (glow + disc);
    }
    return float4(LinearToSrgb(color), 1.0f);
}
