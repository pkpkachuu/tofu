#include <metal_stdlib>
using namespace metal;
struct VSOut{
    float4 position [[position]];
    float3 color;
};
constant float2 kPos[3] = { float2(0, 0), float2(-1, 0), float2(0, 1) };
constant float3 kCol[3] = { float3(1, 0,0), float3(0, 1, 0), float3(0,0, 1) };
vertex VSOut vs_main(uint vid [[vertex_id]]) {
    VSOut o;
    o.position = float4( kPos[vid] , 0.0, 1.0);
    o.color    = kCol[vid];
    return o;
}
fragment float4 fs_main(VSOut in [[stage_in]]) {
    return float4(in.color, 1.0);
}


//cube
struct CubeVertex { packed_float3 pos; packed_float3 col; };
struct CubeOut {
    float4 position [[position]];
    float3 color;
};

vertex CubeOut cube_vs(uint vid [[vertex_id]],
                       constant CubeVertex* verts [[buffer(0)]],
                       constant float4x4& mvp [[buffer(1)]]) {
    CubeOut o;
    o.position = mvp * float4(verts[vid].pos, 1.0);
    o.color = verts[vid].col;
    return o;
}

//prefilled depth does the occlusion
fragment float4 cube_fs(CubeOut in [[stage_in]]) {
    return float4(in.color, 1.0);
}

//bg
struct BgOut { float4 position [[position]]; float2 uv; };

vertex BgOut bg_vs(uint vid [[vertex_id]]) {
    float2 p = float2(float((vid << 1) & 2), float(vid & 2));
    BgOut o;
    o.position = float4(p * 2.0 - 1.0, 0.0, 1.0);
    o.uv = float2(p.x, 1.0 - p.y);
    return o;
}

fragment float4 bg_fs(BgOut in [[stage_in]],
                      texture2d<float> color [[texture(0)]]) {
    constexpr sampler s(filter::linear, address::clamp_to_edge);
    return float4(color.sample(s, in.uv).rgb, 1.0);
}

//debug view, grey = distance
fragment float4 bg_depth_fs(BgOut in [[stage_in]],
                            texture2d<float> depth [[texture(1)]]) {
    uint2 sz = uint2(depth.get_width(), depth.get_height());
    uint2 px = min(uint2(in.uv * float2(sz)), sz - 1);
    float d = depth.read(px).r;
    float g = clamp(d / 10.0, 0.0, 1.0);
    return float4(float3(1.0 - g), 1.0);
}

//prefill
struct PrefillConsts { float nearZ; float farZ; float bias; float pad; };
struct PrefillOut {
    float4 color [[color(0)]];
    float depth [[depth(any)]];
};

fragment PrefillOut bg_prefill_fs(BgOut in [[stage_in]],
                                  constant PrefillConsts& c [[buffer(0)]],
                                  texture2d<float> color [[texture(0)]],
                                  texture2d<float> roomDepth [[texture(1)]]) {
    constexpr sampler s(filter::linear, address::clamp_to_edge);
    uint2 sz = uint2(roomDepth.get_width(), roomDepth.get_height());
    uint2 px = min(uint2(in.uv * float2(sz)), sz - 1);//point sampled, never lerp depth
    float raw = roomDepth.read(px).r;
    float d = raw + c.bias;//bias in metres, pushes the room back a bit so feet dont z fight
    bool valid = (raw > 0.0) && (d < c.farZ);//void/inf/nan fail this
    PrefillOut o;
    o.color = float4(color.sample(s, in.uv).rgb, 1.0);
    o.depth = valid ? c.nearZ * (c.farZ - d) / (d * (c.farZ - c.nearZ)) : 0.0;//0 = infinitely far in reverse z
    return o;
}

//character
struct SkinIn {
    float3 pos [[attribute(0)]];
    float3 nrm [[attribute(1)]];
    float2 uv [[attribute(2)]];
    uint4 joints [[attribute(3)]];
    float4 weights [[attribute(4)]];
};
struct CharFrame { float4x4 viewProj; float4x4 model; float4 lightDir; };
struct CharOut { float4 position [[position]]; float3 nrm; float2 uv; };

vertex CharOut char_vs(SkinIn in [[stage_in]],
                       constant CharFrame& f [[buffer(1)]],
                       constant float4x4* palette [[buffer(2)]]) {//65 joints x 64 bytes is over 4kb so its a real buffer
    float4x4 skin = in.weights.x * palette[in.joints.x]
                  + in.weights.y * palette[in.joints.y]
                  + in.weights.z * palette[in.joints.z]
                  + in.weights.w * palette[in.joints.w];//blend the matrices not the points
    float4 wp = f.model * (skin * float4(in.pos, 1.0));
    CharOut o;
    o.position = f.viewProj * wp;
    o.nrm = normalize((f.model * (skin * float4(in.nrm, 0.0))).xyz);
    o.uv = in.uv;
    return o;
}

fragment float4 char_fs(CharOut in [[stage_in]],
                        constant CharFrame& f [[buffer(1)]],
                        texture2d<float> albedo [[texture(0)]]) {
    constexpr sampler s(filter::linear, address::repeat);
    float3 base = albedo.sample(s, in.uv).rgb;
    float ndl = max(dot(normalize(in.nrm), -f.lightDir.xyz), 0.0);
    float g = dot(base, float3(0.3, 0.59, 0.11));
    base = mix(float3(g), base, 0.6);//room is muted so pull the colour down
    float3 amb = float3(0.16, 0.15, 0.13);//dim warm like the room
    float3 key = float3(0.55, 0.48, 0.36);
    return float4(base * (amb + key * ndl) * f.lightDir.w, 1.0);
}

 
//text and ui rects, one quad per call, coordinates are in a 640x360 ui space
struct GlyphC { float x; float y; float w; float h; float u; float v; float uw; float vh; float r; float g; float b; float a; };
struct TextOut { float4 position [[position]]; float2 uv; };
vertex TextOut text_vs(uint vid [[vertex_id]], constant GlyphC& g [[buffer(0)]]) {
    float2 c = float2(float(vid & 1), float((vid >> 1) & 1));
    float2 p = float2(g.x + c.x * g.w, g.y + c.y * g.h);
    TextOut o;
    o.position = float4(p.x / 640.0 * 2.0 - 1.0, 1.0 - p.y / 360.0 * 2.0, 0.0, 1.0);
    o.uv = float2(g.u + c.x * g.uw, g.v + c.y * g.vh);
    return o;
}
fragment float4 text_fs(TextOut in [[stage_in]], constant GlyphC& g [[buffer(0)]], texture2d<float> atlas [[texture(0)]]) {
    constexpr sampler s(filter::nearest, address::clamp_to_edge);
    float a = atlas.sample(s, in.uv).r;
    return float4(g.r, g.g, g.b, g.a * a);
}

fragment float4 text2_fs(TextOut in [[stage_in]], constant GlyphC& g [[buffer(0)]], texture2d<float> atlas [[texture(0)]]) {
    constexpr sampler s(filter::linear, address::clamp_to_edge);
    float a = atlas.sample(s, in.uv).r;
    return float4(g.r, g.g, g.b, g.a * a);
}
