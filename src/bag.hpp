#pragma once
#include <cmath>
#include "combat.hpp"

//herbs he carries. hall and bay = the ones already taken from there
struct Bag { int herbs = 0; bool hall = false, bay = false, ammo = false; };

constexpr float kHerbHeal = 60.0f, kHerbX = 0.45f, kHerbY = 8.48f;

inline bool nearHerb(const Bag& b, const Player& p) { return !b.hall && std::hypot(p.x - kHerbX, p.y - kHerbY) < 1.1f; }

inline bool useHerb(Bag& b, Fighter& h) {
    if (b.herbs <= 0 || h.dead || h.hp >= tune::cHp) return false;//full hp keeps it for later
    b.herbs--;
    h.hp = std::min(tune::cHp, h.hp + kHerbHeal);
    return true;
}
