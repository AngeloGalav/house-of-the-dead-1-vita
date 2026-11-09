float4 main(float2 uv : TEXCOORD0) : COLOR
{
    float r = length(uv);
    float aa = abs(ddx(r)) + abs(ddy(r));
    return float4(aa, 0.0, 0.0, 1.0);
}
