half4 main(half2 uv : TEXCOORD0, uniform sampler2D t) : COLOR { return tex2D<half4>(t, uv); }
