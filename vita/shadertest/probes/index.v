void main(unsigned int vid : INDEX, uniform float4 uRect, out float4 oPos : POSITION, out float2 oUV : TEXCOORD0)
{
    float2 c = float2(float(vid & 1u), float(vid >> 1));
    oUV = float2(c.x, 1.0 - c.y);
    oPos = float4(uRect.xy + c * uRect.zw, 0.0, 1.0);
}
