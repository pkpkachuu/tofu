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
    o.position = float4( kPos[vid] , 0.0, 1.0);   // use kPos[vid]
    o.color    = kCol[vid];                        // use kCol[vid]
    return o;
}
fragment float4 fs_main(VSOut in [[stage_in]]) {
    return float4(in.color, 1.0);
}