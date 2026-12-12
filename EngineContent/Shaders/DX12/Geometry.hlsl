// SPDX-License-Identifier: MIT
#if defined(INVERT)
#define FIN_GAMMA(c) float4(1.0-(c).rgb,(c).a)
#elif defined(MULA)
#define FIN_GAMMA(c) float4(lerp(float3(1.0,1.0,1.0),(c).rgb,(c).a),(c).a)
#else
#define FIN_GAMMA(c) (c)
#endif
// LINEAR_OUTPUT: the 3D part of the standard look draws into a linear-light HDR target (Docs/R7_COLOR_SPACE.md), so the sRGB value is turned into linear light.
// The alpha still drives the blending of the color; the target keeps it as the share of the pixel the 3D touched.
#if defined(LINEAR_OUTPUT)
float3 SceneLinear(float3 c) { c = saturate(c); return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4); }
float4 LinearOutput(float4 c) { return float4(SceneLinear(c.rgb), c.a); }
#define FIN(c) LinearOutput(FIN_GAMMA(c))
#else
#define FIN(c) FIN_GAMMA(c)
#endif
struct V { float4 p:POSITION; float4 c:COLOR; float2 uv:TEXCOORD; }; struct P { float4 p:SV_POSITION; float4 c:COLOR; float2 uv:TEXCOORD; }; P VS(V v) { P p; p.p=v.p; p.c=v.c; p.uv=v.uv; return p; } float4 PS(P p):SV_TARGET { return FIN(p.c); } Texture2D image:register(t0); SamplerState sampling:register(s0); float4 TexturePS(P p):SV_TARGET
{
    float4 color=image.Sample(sampling,p.uv)*p.c;
    if(color.a<=0)
    {
        discard;
    }
    return FIN(color);
}Texture2D maskImage:register(t1); cbuffer cbMask:register(b0) { uint4 maskInfo; }; float MaskValue(float4 position)
{
    uint w,h;
    maskImage.GetDimensions(w,h);
    uint2 q=uint2(position.xy);
    if(q.x>=w||q.y>=h)
    {
        return 1.0;
    }
    float4 t=maskImage.Load(int3(q,0));
    float m=maskInfo.x==0?t.a:(maskInfo.x==1?t.r:(maskInfo.x==2?t.g:t.b));
    return maskInfo.y!=0?1.0-m:m;
} float4 MaskedPS(P p):SV_TARGET { float4 color=p.c; color.a*=MaskValue(p.p); return FIN(color); } float4 MaskedTexturePS(P p):SV_TARGET
{
    float4 color=image.Sample(sampling,p.uv)*p.c;
    color.a*=MaskValue(p.p);
    if(color.a<=0)
    {
        discard;
    }
    return FIN(color);
}