#pragma once
#include <string>
#include "dialogue.hpp"

//which scene should play next, from where he is and what already happened. every scene sets its own flag at the end
struct Beats {
    std::string next;
    bool walk = false;//wants him by the bed before it starts
    float t = 0;
};

inline void beatTick(Beats& b, Story& s, const std::string& grp, bool doloresDead, bool ambushOver, bool busy, float dt) {
    std::string want; float wait = 0.8f;
    if (grp == "101") {
        if (flagOf(s, "choice") && !flagOf(s, "ending")) want = "ending_cop";
        else if (!flagOf(s, "lockdownSeen")) { want = "cop_intro"; wait = 1.2f; }
        else if (ambushOver && !flagOf(s, "hasGun")) want = "cop_gun";
        else if (flagOf(s, "orderlyDead") && !flagOf(s, "adminHint")) want = "cop_plan";
    } else if (grp == "hall") {
        if (doloresDead && !flagOf(s, "orderlyDead")) { want = "orderly_dead"; wait = 1.8f; }//let her hit the floor first
    }
    if (want != b.next) { b.next = want; b.t = 0; }
    if (want.empty() || busy || s.active || b.walk) return;
    b.t += dt;
    if (b.t >= wait) { b.t = 0; if (grp == "101") b.walk = true; else startScene(s, want); }
}
