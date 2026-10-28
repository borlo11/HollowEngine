// Vertex shader of the instanced color pass: every per-object matrix comes from the per-instance stream (slot 1),
// so no constant buffer is read. (b3 belongs to the shadow pass's light matrix, see ShaderConstants.h.)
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
struct VertexOutput
{
    float4 position : SV_POSITION;
    float4 color : COLOR0;
    float2 uv : TEXCOORD0;
    float3 worldPosition : TEXCOORD1;
    float3 worldNormal : TEXCOORD2;
};
VertexOutput main(VertexInput input)
{
    VertexOutput output;
    float4 localPosition = float4(input.position, 1.0f);
    output.position = mul(localPosition, input.instanceWorldViewProjection);
    output.color = input.color;
    output.uv = input.uv;
    output.worldPosition = mul(localPosition, input.instanceWorld).xyz;
    output.worldNormal = input.normal.x * input.instanceNormalMatrix[0].xyz
        + input.normal.y * input.instanceNormalMatrix[1].xyz
        + input.normal.z * input.instanceNormalMatrix[2].xyz;
    return output;
}
