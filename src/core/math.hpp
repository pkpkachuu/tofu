#pragma once
#include <simd/simd.h>
#include <cmath>
inline simd::float4x4 translate(simd::float3 t){
    simd::float4x4 m = matrix_identity_float4x4;
    m.columns[3] = simd::float4{t.x, t.y, t.z, 1};
    return m;
}
inline simd::float4x4 scale(simd::float3 s){
    simd::float4x4 m = matrix_identity_float4x4;
   m.columns[0] = simd::float4{s.x, 0,0,0};
   m.columns[1] = simd::float4{0, s.y,0,0};
   m.columns[2] = simd::float4{0, 0, s.z, 0};
   m.columns[3] = simd::float4{0,0,0, 1};
    return m;
}
inline simd::float4x4 rotateZ(float radians){
    float c = std::cos(radians);
    float s = std::sin(radians);
    simd::float4x4 m = matrix_identity_float4x4;
    m.columns[0] = simd::float4{c,s,0,0};
    m.columns[1] = simd::float4{-s,c,0,0};
    return m;
}

inline simd::float4x4 lookAt(simd::float3 eye, simd::float3 target, simd::float3 up){
    simd::float3 f = simd::normalize(target - eye);
    simd::float3 r = simd::normalize(simd::cross(f, up));  
    simd::float3 u = simd::normalize(simd::cross(r,f));  
    simd::float4x4 m = matrix_identity_float4x4;
    m.columns[0] = simd::float4{ r.x, u.x, -f.x, 0 };
    m.columns[1] = simd::float4{r.y, u.y, -f.y,0};
    m.columns[2] = simd::float4{r.z, u.z, -f.z,0};
    m.columns[3] = simd::float4{-simd::dot(r,eye), -simd::dot(u,eye), simd::dot(f,eye),1};
    return m;
}