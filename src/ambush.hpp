#pragma once
#include <string>
#include "dialogue.hpp"

//admin room: type the password, the door opens on its own, one zombie walks in, two more wait in the hall
struct Ambush {
    int step = 0;//0 locked pc, 1 solved, 2 door is opening, 3 fight, 4 hall ones are out
    float t = 0, wrong = 0;
    bool pc = false, nearPc = false, noted = false, door = false;
    std::string typed;
    bool wantPc = false, said = false;
};

enum class AmbushDo { Nothing, OpenDoor, SpawnAdmin, SpawnHall };

constexpr const char* kPassword = "FALLINKID";

inline void pcOpen(Ambush& a, Story& s) {
    if (a.step != 0) return;
    if (!a.noted) { a.noted = true; a.wantPc = true; startScene(s, "terminal_note"); return; }//reads the note first, then the password box
    a.pc = true; a.typed.clear(); a.wrong = 0;
}

//key is an sdl keycode, letters are plain ascii
inline void pcKey(Ambush& a, Story& s, int key, bool upper = false) {
    if (key == 27) { a.pc = false; return; }
    if (key == 8) { if (!a.typed.empty()) a.typed.pop_back(); return; }
    if (key == 13) {
        std::string up = a.typed;
        for (char& c : up) if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        if (up == kPassword) { a.pc = false; a.step = 1; a.t = 0; startScene(s, "terminal_ok"); s.flags["cardLevel"] = 2; }
        else { a.typed.clear(); a.wrong = 1.5f; }
        return;
    }
    if (a.typed.size() >= 20) return;
    if (key >= 'a' && key <= 'z') { a.typed += (char)(upper ? key - 'a' + 'A' : key); a.wrong = 0; }
    else if (key == ' ' || (key >= '0' && key <= '9')) { a.typed += (char)key; a.wrong = 0; }
}

inline AmbushDo ambushTick(Ambush& a, Story& s, const std::string& grp, bool doorBusy, float dt) {
    if (a.wrong > 0) a.wrong -= dt;
    if (a.wantPc && !s.active) { a.wantPc = false; pcOpen(a, s); }
    if (a.step == 1 && grp == "admin" && !doorBusy) {
        if (s.active) return AmbushDo::Nothing;//let him finish
        a.t += dt;
        if (a.t > 0.6f) { a.step = 2; a.door = true; return AmbushDo::OpenDoor; }
    } else if (a.step == 2 && !a.door) { a.step = 3; return AmbushDo::SpawnAdmin; }
    else if (a.step == 3 && grp == "hall" && !doorBusy && flagOf(s, "hasGun")) { a.step = 4; return AmbushDo::SpawnHall; }
    return AmbushDo::Nothing;
}
