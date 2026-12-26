#include "game.hpp"
#include <cstdio>
static void check(const char* name, bool got, bool want){
    if(got==want){
        printf("Test %s: PASS\n",name);
    }
    else printf("Test: %s FAIL\n", name);
}
int main(){
    World w;
    w.boxes.push_back(Box{0,0,2,2});
    check("inside", blocked(w,1,1,0), true);
    check("outside", blocked(w,3,1,0), false);
    check("edge", blocked(w,2,1,0), true);
    World e;
    check("empty world", blocked(e,1,1,0), false);
    check("radius", blocked(w,2.2f,1,0.3f), true);
    Player p{-0.5f, 1, 0};
    moveSlide(w, p, 0.5f, 0, 0.3f);
    check("slide: head-on blocked", p.x == -0.5f, true);

    Player q{-0.4f, 1, 0};
    moveSlide(w, q, 0.5f, 0.5f, 0.3f);
    check("slide: x refused", q.x == -0.4f, true);
    check("slide: y allowed", q.y == 1.5f, true);
    return 0;
}