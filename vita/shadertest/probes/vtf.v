void main(float3 aPos, float aPal, uniform sampler2D uPal, uniform float4x4 uMvp,
          out float4 oPos : POSITION, out float4 oCol : TEXCOORD0)
{
    float4 p = tex2Dlod(uPal, float4((aPal + 0.5) / 1024.0, 0.5, 0.0, 0.0));
    oCol = p;
    oPos = mul(uMvp, float4(aPos, 1.0));
}
