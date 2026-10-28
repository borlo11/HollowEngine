Texture2D sourceTexture : register(t0);
SamplerState sourceSampler : register(s0);

// CPU mirror: two 16-byte registers. texelSize describes the current scene target.
cbuffer PostData : register(b0) {
    float exposure;
    float contrast;
    float2 texelSize;
    uint antiAliasing;
    float3 padding;
};

float Luminance(float3 color) {
    return dot(color, float3(0.299, 0.587, 0.114));
}

float3 FilterEdge(float2 uv, float3 center) {
    // A small FXAA search across the local edge removes single-pixel stair steps while
    // retaining uniform regions exactly. Samples use the production bilinear sampler.
    const float3 northWest = sourceTexture.Sample(sourceSampler, uv + texelSize * float2(-1, -1)).rgb;
    const float3 northEast = sourceTexture.Sample(sourceSampler, uv + texelSize * float2(1, -1)).rgb;
    const float3 southWest = sourceTexture.Sample(sourceSampler, uv + texelSize * float2(-1, 1)).rgb;
    const float3 southEast = sourceTexture.Sample(sourceSampler, uv + texelSize * float2(1, 1)).rgb;
    const float lumaCenter = Luminance(center);
    const float lumaNW = Luminance(northWest);
    const float lumaNE = Luminance(northEast);
    const float lumaSW = Luminance(southWest);
    const float lumaSE = Luminance(southEast);
    const float lumaMin = min(lumaCenter, min(min(lumaNW, lumaNE), min(lumaSW, lumaSE)));
    const float lumaMax = max(lumaCenter, max(max(lumaNW, lumaNE), max(lumaSW, lumaSE)));
    // A single initialized return avoids FXC /Od's false uninitialized-return diagnostic
    // when an inlined helper combines texture derivatives with an early return.
    float3 result = center;
    if (lumaMax - lumaMin >= max(0.0312, lumaMax * 0.125)) {
        float2 direction = float2(
            -((lumaNW + lumaNE) - (lumaSW + lumaSE)),
            (lumaNW + lumaSW) - (lumaNE + lumaSE));
        const float reduction = max((lumaNW + lumaNE + lumaSW + lumaSE) * (0.25 / 8.0), 1.0 / 128.0);
        const float inverseMinimum = rcp(min(abs(direction.x), abs(direction.y)) + reduction);
        direction = clamp(direction * inverseMinimum, -8.0, 8.0) * texelSize;

        const float3 narrow = 0.5 * (
            sourceTexture.Sample(sourceSampler, uv + direction * (1.0 / 3.0 - 0.5)).rgb +
            sourceTexture.Sample(sourceSampler, uv + direction * (2.0 / 3.0 - 0.5)).rgb);
        const float3 wide = narrow * 0.5 + 0.25 * (
            sourceTexture.Sample(sourceSampler, uv - direction * 0.5).rgb +
            sourceTexture.Sample(sourceSampler, uv + direction * 0.5).rgb);
        const float lumaWide = Luminance(wide);
        result = lumaWide < lumaMin || lumaWide > lumaMax ? narrow : wide;
    }
    return result;
}

float4 main(float4 position : SV_POSITION, float2 uv : TEXCOORD0) : SV_TARGET {
    const float4 source = sourceTexture.Sample(sourceSampler, uv);
    // The off branch retains the original color operations and center alpha unchanged.
    float3 color = source.rgb;
    if (antiAliasing != 0) {
        color = FilterEdge(uv, color);
    }
    color = max(color * exp2(exposure), 0);
    color = (color - 0.5) * contrast + 0.5;
    return float4(saturate(color), source.a);
}
