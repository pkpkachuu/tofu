#pragma once
#include<vector>
#include<cstdint>
#include <cmath>
struct Box{float x0,y0,x1,y1;};
//top down grid made from the depth map, 0.1 m cells, row 0 = smallest world y
struct GridMap {
    float x0 = 0, y0 = 0;//world corner of cell (0,0)
    int w = 0, h = 0;
    std::vector<uint8_t> wall;//1 = blocked
    bool valid() const { return w > 0; }
};
inline bool cellBlocked(const GridMap& m, int cx, int cy) {
    if (cx < 0 || cy < 0 || cx >= m.w || cy >= m.h) return true;//off the map counts as wall
    return m.wall[(size_t)cy * m.w + cx] != 0;
}
struct World{
    std::vector<Box> boxes;
    Box bounds{-1e9f, -1e9f, 1e9f, 1e9f};  //huge by default
    GridMap map;
};
inline bool blocked (const World& w, float x, float y, float r){
    //outside the room walls, grown inward by r
    if (x<(w.bounds.x0+r) || x>(w.bounds.x1-r) || y<(w.bounds.y0+r) || y>(w.bounds.y1-r)) return true;
    if (w.map.valid()) {
        const float cell = 0.1f;
        int ca = (int)std::floor((x - r - w.map.x0) / cell), cb = (int)std::floor((x + r - w.map.x0) / cell);
        int ja = (int)std::floor((y - r - w.map.y0) / cell), jb = (int)std::floor((y + r - w.map.y0) / cell);
        for (int j = ja; j <= jb; j++)
            for (int i = ca; i <= cb; i++)
                if (cellBlocked(w.map, i, j)) return true;
    }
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
    const float moveSpeed = 1.02f;   //world units per second
    const float r = 0.2f;
    //turn first
    p.yaw += in.turn * turnSpeed * dt;
    //then walk along the new facing
    float dx = std::cos(p.yaw)*in.move*moveSpeed*dt;
    float dy = std::sin(p.yaw)*in.move*moveSpeed*dt;
    moveSlide(w, p, dx, dy, r);
}
