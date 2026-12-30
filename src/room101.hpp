#pragma once
#include "game.hpp"

inline World makeRoom101(){
    World w;
    w.boxes.push_back(Box{2.65f, -1.50f, 4.50f, -0.60f});//bookshelf
    w.boxes.push_back(Box{-0.70f, -1.45f, 0.80f, -0.20f});//side table
    w.boxes.push_back(Box{-1.55f, 3.00f, 0.10f, 4.00f});//wheelchair
    w.boxes.push_back(Box{-1.75f, 0.45f, 1.35f, 2.25f});//bed
    w.bounds = Box{-1.80f, -1.55f, 4.40f, 4.30f};
    return w;
}
inline World makeHall(){
    World w;
    w.bounds = Box{0.0f, 0.0f, 6.0f, 15.0f};//rough outer edges, the depth grid does the rest
    return w;
}
inline World makeAdmin(){
    World w;
    w.bounds = Box{0.0f, 0.0f, 4.0f, 5.0f};
    return w;
}