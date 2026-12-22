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
inline simd::float4x4 perspectiveRevZ(float fovY, float aspect, float n, float f){
    float g = 1.0f / std::tan(fovY / 2.0f);
    float A = n / (f - n);
    float B = n * f / (f - n);
    simd::float4x4 m = matrix_identity_float4x4;
    m.columns[0] = simd::float4{ g / aspect, 0, 0, 0 };
    m.columns[1] = simd::float4{ 0, g, 0, 0 };
    m.columns[2] = simd::float4{ 0, 0, A, -1 };
    m.columns[3] = simd::float4{ 0, 0, B, 0 };
    return m;
}
inline simd::float4x4 inverseRigid(simd::float4x4 m){
    simd::float4 c0 = m.columns[0], c1 = m.columns[1], c2 = m.columns[2], t = m.columns[3];
    simd::float4x4 r = matrix_identity_float4x4;
    r.columns[0] = simd::float4{ c0.x, c1.x, c2.x, 0 };
    r.columns[1] = simd::float4{ c0.y, c1.y, c2.y, 0 };
    r.columns[2] = simd::float4{ c0.z, c1.z, c2.z, 0 };
    r.columns[3] = simd::float4{ -(c0.x*t.x + c0.y*t.y + c0.z*t.z),
                                 -(c1.x*t.x + c1.y*t.y + c1.z*t.z),
                                 -(c2.x*t.x + c2.y*t.y + c2.z*t.z), 1 };
    return r;
}
