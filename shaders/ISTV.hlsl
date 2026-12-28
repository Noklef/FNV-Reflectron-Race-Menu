// Replaces the race menu's screen effect (image-space effect 30). Loaded by Shader Loader - NVSE.
// The original splits the screen at u = 0.56 and enlarges the right part. This one shows the texture unchanged.
sampler2D Src0 : register(s0);

float4 main(float2 uv : TEXCOORD0) : COLOR0 {
    return float4(tex2D(Src0, uv).rgb, 1);
}
