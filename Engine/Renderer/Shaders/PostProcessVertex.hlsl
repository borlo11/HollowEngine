struct Out
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

Out main(uint vertexId : SV_VertexID)
{
    Out o;
    float2 p = float2((vertexId << 1) & 2, vertexId & 2);
    o.position = float4(p * float2(2, -2) + float2(-1, 1), 0, 1);
    // The oversized triangle extends to UV 2; its visible viewport interpolates 0..1 on both axes.
    o.uv = p;
    return o;
}
