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
    uint Method;
    float First, Second, Padding;
    float4 Foreground[3];
};

// Sort channels by their values in the picked screen color. For a green key,
// p.x is G. A magenta key instead uses the missing (green) component.
float3 OrderedChannels(float3 p)
{
    float3 k = KeyColor;
    if (k.x < k.y) { k.xy = k.yx; p.xy = p.yx; }
    if (k.y < k.z) { k.yz = k.zy; p.yz = p.zy; }
    if (k.x < k.y) { k.xy = k.yx; p.xy = p.yx; }
    if (k.x - k.y < k.y - k.z) p = 1.0f - p.zyx;
    return p;
}

float Excess(float3 rgb, float balance)
{
    float3 p = OrderedChannels(rgb);
    return p.x - lerp(min(p.y,p.z), max(p.y,p.z), balance);
}

float3 Fetch(int2 p)
{
    return Src.Load(int3(clamp(p, SrcOrigin, SrcOrigin + int2(Extent) - 1), 0)).rgb;
}

float ChromaDistance(float3 rgb)
{
    // OBS uses video-range BT.709 Cb/Cr. Offsets cancel in a difference.
    return (224.0f/255.0f) * length(D3D12RgbToBt709Signal(rgb - KeyColor).yz);
}

float PolyDistance(float3 delta)
{
    // Intersection of a cube and an octahedron (14 planar faces).
    float3 a = abs(delta);
    return max(max(a.x,max(a.y,a.z)), dot(a, float3(.5f,.5f,.5f)));
}

bool InsideScreenPolyhedron(float3 rgb)
{
    float3 delta = rgb - KeyColor;
    if (PolyDistance(delta) > First) return false;
    [unroll] for (int i=0; i<3; ++i) {
        float3 axis = Foreground[i].rgb - KeyColor;
        float norm2 = dot(axis,axis);
        // Clip the screen hull toward each protected color. Equality protects foreground.
        if (norm2 > 1e-8f && dot(delta,axis) >= (1.0f - Second) * norm2 && dot(delta,axis) > 0.f)
            return false;
    }
    return true;
}

bool LocalMixture(float3 rgb, int2 pos)
{
    // Average nearby observations consistent with each user exemplar. The
    // exemplar itself is one observation, keeping flat or missing regions stable.
    float3 bg = KeyColor;
    float bgCount = 1;
    float3 fg[3]; float counts[3];
    [unroll] for (int j=0; j<3; ++j) { fg[j]=Foreground[j].rgb; counts[j]=1; }
    [unroll] for (int y=-1; y<=1; ++y) {
        [unroll] for (int x=-1; x<=1; ++x) {
            float3 neighbor=Fetch(pos+int2(x,y)*2);
            if (distance(neighbor, KeyColor) <= 0.12f) { bg+=neighbor; bgCount++; }
            [unroll] for (int i=0; i<3; ++i) {
                if (distance(neighbor,Foreground[i].rgb) <= 0.12f) { fg[i]+=neighbor; counts[i]++; }
            }
        }
    }
    bg /= bgCount;
    float bestError = 4.f, bestWeight = 0.f;
    [unroll] for (int i=0; i<3; ++i) {
        float3 f = fg[i]/counts[i];
        float3 segment = bg-f;
        float len2 = dot(segment,segment);
        if (len2 < 1e-8f) continue;
        float w = saturate(dot(rgb-f,segment)/len2);
        float3 residual = rgb-(f+w*segment);
        float error = dot(residual,residual);
        if (error < bestError || (error == bestError && w < bestWeight)) {
            bestError = error; bestWeight = w;
        }
    }
    return bestWeight >= First && bestError <= Second*Second + 1e-8f;
}

bool BackgroundPixel(float3 rgb, int2 pos)
{
    if (Method == 0) {
        float2 p = D3D12RgbToBt709Signal(rgb).yz;
        float2 key = D3D12RgbToBt709Signal(KeyColor).yz;
        float scale = length(p)*length(key);
        return scale > 1e-8f && Excess(rgb,1.0f) + 1e-6f >= Second &&
               dot(p,key) >= (First-1e-6f)*scale;
    }
    if (Method == 1) {
        float screen = Excess(KeyColor,Second);
        float excess = Excess(rgb,Second);
        return screen > 1e-6f && excess > 0 && excess + 1e-6f >= First*screen;
    }
    if (Method == 2) {
        float center = ChromaDistance(rgb);
        if (Second == 0) return center <= First;
        float neighbors =
            ChromaDistance(0.5f*(Fetch(pos+int2(1,0))+Fetch(pos+int2(1,1)))) +
            ChromaDistance(0.5f*(Fetch(pos-int2(1,0))+Fetch(pos-int2(1,1)))) +
            ChromaDistance(0.5f*(Fetch(pos+int2(0,-1))+Fetch(pos+int2(1,-1)))) +
            ChromaDistance(0.5f*(Fetch(pos+int2(0,1))+Fetch(pos+int2(-1,1))));
        return lerp(center,(center+2.f*neighbors)/9.f,Second) <= First;
    }
    if (Method == 3) return InsideScreenPolyhedron(rgb);
    return LocalMixture(rgb,pos);
}

[numthreads(16, 16, 1)]
void main(uint3 tid : SV_DispatchThreadID)
{
    if (any(tid.xy >= Extent)) return;
    // Typed RGBA and BGRA views both expose logical RGBA.
    float4 pixel = Src.Load(int3(SrcOrigin + int2(tid.xy), 0));
    if (OutputMode == 2) {
        bool match = BackgroundPixel(pixel.rgb,SrcOrigin+int2(tid.xy));
        Dst[DstOrigin + int2(tid.xy)] = match ? 0.0f : 1.0f;
        return;
    }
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
