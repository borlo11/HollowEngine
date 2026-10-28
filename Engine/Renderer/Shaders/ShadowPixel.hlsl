// Only alpha-tested materials use a shadow pixel shader; opaque casters stay depth-only.
Texture2D albedoTexture : register(t0);
SamplerState albedoSampler : register(s0);
cbuffer MaterialData : register(b1) {
    float4 baseColor;
    float specularIntensity;
    float shininess;
    float normalEnabled;
    float normalStrength;
    float4 surfaceParams;
    float4 uvVelocity;
};
cbuffer FrameTime : register(b2) { float3 cameraPosition; float frameTimeSeconds; };
void main(float4 position : SV_POSITION, float2 uv : TEXCOORD0, float alpha : COLOR0) {
    float2 animatedUv = uv;
    if (any(uvVelocity.xy != 0)) animatedUv += uvVelocity.xy * frameTimeSeconds;
    float coverage = albedoTexture.Sample(albedoSampler, animatedUv).a * baseColor.a * alpha;
    clip(coverage - surfaceParams.x);
}
