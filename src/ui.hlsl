// One instanced quad type draws everything: rounded boxes, borders, gradients, shadows, glyphs.
cbuffer Frame : register(b0) { float2 inv_size; float2 inv_images; };
Texture2D<float> atlas : register(t0);
Texture2D<float4> images : register(t1);
SamplerState smooth_clamp : register(s0);

struct VsIn {
    float4 rect  : RECT;    // x0 y0 x1 y1, pixels
    float4 uv    : TEXUV;   // atlas texels
    float4 clip  : CLIPR;
    float4 param : PARAM;   // radius, border width, softness, kind (0 box, 1 glyph, 2 image)
    float4 c0    : COLA;    // top
    float4 c1    : COLB;    // bottom
    float4 bc    : COLC;    // border
    uint   vid   : SV_VertexID;
};

struct PsIn {
    float4 pos : SV_Position;
    float2 local : LOCAL;
    float2 uv : TEXUV;
    nointerpolation float2 half_size : HALFS;
    nointerpolation float4 param : PARAM;
    float4 col : COLA;
    nointerpolation float4 bc : COLC;
};

PsIn vs_main(VsIn i) {
    float2 corner = float2(i.vid & 1, i.vid >> 1);
    float2 size = i.rect.zw - i.rect.xy;
    float grow = i.param.z > 0 ? i.param.z : 0;
    float2 p = lerp(i.rect.xy - grow, i.rect.zw + grow, corner);
    p = clamp(p, i.clip.xy, i.clip.zw);          // clipping happens in geometry, not in state changes
    float2 t = (p - i.rect.xy) / max(size, 0.001);

    PsIn o;
    o.pos = float4(p * inv_size * float2(2, -2) + float2(-1, 1), 0, 1);
    o.half_size = size * 0.5;
    o.local = p - i.rect.xy - o.half_size;
    o.uv = lerp(i.uv.xy, i.uv.zw, t);
    o.param = i.param;
    o.col = lerp(i.c0, i.c1, t.y);
    o.bc = i.bc;
    return o;
}

float4 ps_main(PsIn i) : SV_Target {
    if (i.param.w == 1) {
        float a = atlas.Load(int3(i.uv, 0));
        // Contrast boost, stronger for light text, which looks thin when blended in sRGB space.
        float lum = dot(i.col.rgb, float3(0.30, 0.59, 0.11));
        float k = lerp(0.15, 0.7, lum);
        a = a * (k + 1) / (a * k + 1);
        a *= i.col.a;
        return float4(i.col.rgb * a, a);
    }
    float r = i.param.x;
    float2 q = abs(i.local) - i.half_size + r;
    float d = min(max(q.x, q.y), 0) + length(max(q, 0)) - r;
    float cover = i.param.z > 0 ? 1 - smoothstep(-i.param.z, i.param.z, d) : saturate(0.5 - d);
    float4 fill = float4(i.col.rgb * i.col.a, i.col.a);
    if (i.param.w > 1.5) fill = images.SampleLevel(smooth_clamp, i.uv * inv_images, 0) * i.col.a;
    if (i.param.y > 0) {
        float edge = saturate(0.5 + d + i.param.y);
        float4 b = float4(i.bc.rgb * i.bc.a, i.bc.a);
        fill = lerp(fill, b + fill * (1 - b.a), edge);
    }
    return fill * cover;
}
