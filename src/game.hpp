#pragma once
#include<vector>
#include <cmath>
struct Box{float x0,y0,x1,y1;};
struct World{
    std::vector<Box> boxes;
    Box bounds{-1e9f, -1e9f, 1e9f, 1e9f};  //huge by default
};
inline bool blocked (const World& w, float x, float y, float r){
    //outside the room walls, grown inward by r
    if (x<(w.bounds.x0+r) || x>(w.bounds.x1-r) || y<(w.bounds.y0+r) || y>(w.bounds.y1-r)) return true;
    for(const Box& b :w.boxes){
        if (x>=(b.x0-r) && x<=(b.x1+r) && y>=(b.y0-r) && y<=(b.y1+r)) return true;
    }
     return false;
}
struct Player{ float x, y, yaw; };

inline void moveSlide(const World& w, Player& p, float dx, float dy, float r){
   
    if(!blocked(w,p.x+dx,p.y,r) ) p.x += dx;
    if(!blocked(w,p.x,p.y+dy,r)) p.y += dy;
}
struct Input{ float turn, move; };   

inline void updatePlayer(const World& w, Player& p, Input in, float dt){
    const float turnSpeed = 2.5f;   //radians per second
    const float moveSpeed = 1.5f;   //world units per second
    const float r = 0.4f;
    //turn first
    p.yaw += in.turn * turnSpeed * dt;
    //then walk along the new facing
    float dx = std::cos(p.yaw)*in.move*moveSpeed*dt;
    float dy = std::sin(p.yaw)*in.move*moveSpeed*dt;
    moveSlide(w, p, dx, dy, r);
}
