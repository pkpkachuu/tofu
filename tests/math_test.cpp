#include "core/math.hpp"
#include <cstdio>
bool approx(float a, float b){ return std::fabs(a - b) < 1e-4f; }
static void check(const char* name, simd::float4 got, simd::float4 want){
    bool ok = approx(got.x, want.x) && approx(got.y, want.y)
           && approx(got.z, want.z) && approx(got.w, want.w);
    if(ok) printf("PASS %s\n", name);
    else   printf("FAIL %s: got %f %f %f %f, want %f %f %f %f\n", name,
                  got.x, got.y, got.z, got.w, want.x, want.y, want.z, want.w);
}
int main(){
    simd::float4 p = translate(simd::float3{1,2,3}) * simd::float4{0,0,0,1};
    //expected{1,2,3,1}
    if(p.x==1 && p.y==2 && p.z==3 && p.w==1){
        printf("PASS Test: translate \n");
    }
    else printf("FAIL Test: translate\n");
    p = scale(simd::float3{2,3,4}) * simd::float4{1,1,1,1}; //expected{2,3,4,1}
    if(p.x==2 && p.y==3 && p.z==4 && p.w==1){
        printf("PASS Test: scale\n");
    }
    else printf("FAIL Test: scale\n");
    p = rotateZ(3.14159265f / 2) * simd::float4{1,0,0,1};
    //expected {0,1,0,1}
    if (approx(p.x,0) && approx(p.y,1) && approx(p.z,0) && approx(p.w,1)){
        printf("PASS Test: rotate \n");
    }
    else printf("FAIL Test: rotate\n");
   
    simd::float3 eye{3,4,5}, target{0,0,0}, up{0,0,1};
    simd::float4x4 V = lookAt(eye, target, up);
    float d = simd::length(target - eye);

    check("lookAt: eye goes to origin", V * simd::float4{3,4,5,1}, simd::float4{0,0,0,1});
    check("lookAt: target is straight ahead", V * simd::float4{0,0,0,1}, simd::float4{0,0,-d,1});
    float fov = 3.14159265f / 3, asp = 16.0f / 9, n = 0.1f, F = 100.0f;
    simd::float4x4 P = perspectiveRevZ(fov, asp, n, F);

    simd::float4 c = P * simd::float4{0, 0, -n, 1};   //a point on the near plane
    check("persp: near -> depth 1", c / c.w, simd::float4{0, 0, 1, 1});

    c = P * simd::float4{0, 0, -F, 1};                 //a point on the far plane
    check("persp: far -> depth 0", c / c.w, simd::float4{0, 0, 0, 1});

    float dist = 10.0f, ty = dist * std::tan(fov / 2);  
    c = P * simd::float4{ty * asp, ty, -dist, 1};
    c = c / c.w;
    printf("persp edge: x=%f y=%f (both should be 1)\n", c.x, c.y);
    simd::float4 p0{1,2,3,1};
    check("inverseRigid round trip", inverseRigid(V) * (V * p0), p0);
    return 0;
}