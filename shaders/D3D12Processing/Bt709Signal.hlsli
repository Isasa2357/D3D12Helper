#ifndef D3D12_BT709_SIGNAL_HLSLI
#define D3D12_BT709_SIGNAL_HLSLI

// Normalized nonlinear RGB to unquantized Y', Cb and Cr (neutral chroma is zero).
float3 D3D12RgbToBt709Signal(float3 rgb)
{
    float y = dot(rgb, float3(0.212600f, 0.715200f, 0.072200f));
    return float3(y, (rgb.b - y) / 1.855600f, (rgb.r - y) / 1.574800f);
}

#endif
