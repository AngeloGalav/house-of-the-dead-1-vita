float4 main(float4 pos : WPOS, float2 uv : TEXCOORD0) : COLOR
{
    int2 q = int2(pos.xy) & 3;
    float r = length(uv);
    float aa = fwidth(r);
    return float4(float(q.x) / 3.0, float(q.y) / 3.0, aa, pos.w);
}
