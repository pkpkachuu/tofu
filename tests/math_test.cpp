#include "core/math.hpp"
#include <cstdio>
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
    return 0;
    
}