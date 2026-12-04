#ifndef D3D12_PROCESSING_REGION_EFFECT_COMMON_HLSLI
#define D3D12_PROCESSING_REGION_EFFECT_COMMON_HLSLI
#define THREAD_GROUP_X 16
#define THREAD_GROUP_Y 16

static const uint REGION_SHAPE_CIRCLE = 0;
static const uint REGION_SHAPE_RECT = 1;

static const uint REGION_SELECTION_INSIDE = 0;
static const uint REGION_SELECTION_OUTSIDE = 1;

static const uint REGION_EFFECT_COPY = 6;
static const uint REGION_EFFECT_DARKEN = 0;
static const uint REGION_EFFECT_TINT = 1;
static const uint REGION_EFFECT_GRAYSCALE = 2;
static const uint REGION_EFFECT_HIGHLIGHT = 3;
static const uint REGION_EFFECT_ALPHA_FADE = 4;
static const uint REGION_EFFECT_VIGNETTE = 5;

cbuffer RegionEffectConstants : register(b0)
{
    uint SrcWidth;
    uint SrcHeight;
    uint DstWidth;
    uint DstHeight;

    int SrcX;
    int SrcY;
    int DstX;
    int DstY;

    uint Shape;
    uint Effect;
    uint Selection;
    uint Reserved0;

    float CenterX;
    float CenterY;
    float Radius;
    float EdgeSoftness;

    float RectX;
    float RectY;
    float RectWidth;
    float RectHeight;

    float DarkenFactor;
    float TintStrength;
    float GrayscaleStrength;
    float HighlightStrength;

    float VignetteStrength;
    float AlphaFactor;
    float Reserved1;
    float Reserved2;

    float4 TintColor;
    float4 HighlightColor;
};

Texture2D<float4> Src : register(t0);
RWTexture2D<float4> Dst : register(u0);

bool InDispatchRect(uint2 p)
{
    return p.x < DstWidth && p.y < DstHeight;
}

float CircleInsideFactor(float2 pos)
{
    float d = length(pos - float2(CenterX, CenterY));
    if (EdgeSoftness <= 0.00001f) {
        return d <= Radius ? 1.0f : 0.0f;
    }
    return 1.0f - smoothstep(Radius, Radius + EdgeSoftness, d);
}

float RectInsideFactor(float2 pos)
{
    float2 halfSize = float2(RectWidth, RectHeight) * 0.5f;
    float2 center = float2(RectX, RectY) + halfSize;
    float2 q = abs(pos - center) - halfSize;
    float outsideDistance = length(max(q, float2(0.0f, 0.0f)));
    float insideDistance = min(max(q.x, q.y), 0.0f);
    float signedDistance = outsideDistance + insideDistance;

    if (EdgeSoftness <= 0.00001f) {
        return signedDistance <= 0.0f ? 1.0f : 0.0f;
    }
    return 1.0f - smoothstep(0.0f, EdgeSoftness, signedDistance);
}

float RegionMask(float2 dstPixelCenter)
{
    float inside = Shape == REGION_SHAPE_RECT ? RectInsideFactor(dstPixelCenter) : CircleInsideFactor(dstPixelCenter);
    return Selection == REGION_SELECTION_OUTSIDE ? (1.0f - inside) : inside;
}

float4 ApplyRegionEffect(float4 color, float mask)
{
    mask = saturate(mask);

    if (Effect == REGION_EFFECT_COPY) {
        return color;
    }

    if (Effect == REGION_EFFECT_DARKEN) {
        color.rgb *= lerp(1.0f, DarkenFactor, mask);
        return saturate(color);
    }

    if (Effect == REGION_EFFECT_TINT) {
        color.rgb = lerp(color.rgb, TintColor.rgb, saturate(TintStrength * mask));
        return saturate(color);
    }

    if (Effect == REGION_EFFECT_GRAYSCALE) {
        float gray = dot(color.rgb, float3(0.2126f, 0.7152f, 0.0722f));
        color.rgb = lerp(color.rgb, float3(gray, gray, gray), saturate(GrayscaleStrength * mask));
        return saturate(color);
    }

    if (Effect == REGION_EFFECT_HIGHLIGHT) {
        color.rgb = lerp(color.rgb, saturate(color.rgb + HighlightColor.rgb * HighlightStrength), mask);
        return saturate(color);
    }

    if (Effect == REGION_EFFECT_ALPHA_FADE) {
        color.a *= lerp(1.0f, AlphaFactor, mask);
        return saturate(color);
    }

    if (Effect == REGION_EFFECT_VIGNETTE) {
        float vignetteMask = saturate(mask * VignetteStrength);
        color.rgb *= lerp(1.0f, DarkenFactor, vignetteMask);
        return saturate(color);
    }

    return color;
}

#endif
