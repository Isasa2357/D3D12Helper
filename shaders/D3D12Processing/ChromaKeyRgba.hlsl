#include "Bt709Signal.hlsli"

Texture2D<float4> Src : register(t0);
RWTexture2D<float4> Dst : register(u0);
cbuffer ChromaKeyConstants : register(b0) {
    uint2 Extent;
    int2 SrcOrigin;
    int2 DstOrigin;
    float Tolerance;
    float Softness;
    float3 KeyColor;
    uint OutputMode;
};

[numthreads(16, 16, 1)]
void main(uint3 tid : SV_DispatchThreadID)
{
    if (any(tid.xy >= Extent)) return;
    // Typed RGBA and BGRA views both expose logical RGBA.
    float4 pixel = Src.Load(int3(SrcOrigin + int2(tid.xy), 0));
    // The color matrix is linear in the RGB signal. Subtract first so an exact
    // match produces exact zero even when the compiler contracts operations.
    float2 chromaDifference = D3D12RgbToBt709Signal(pixel.rgb - KeyColor).yz;
    float delta = length(chromaDifference) - Tolerance;
    float matte = 0.0f;
    if (delta > 0.0f) {
        matte = Softness > 0.0f ? smoothstep(0.0f, 1.0f, saturate(delta / Softness)) : 1.0f;
    }
    Dst[DstOrigin + int2(tid.xy)] = OutputMode == 1 ? matte.xxxx : float4(pixel.rgb, pixel.a * matte);
}
