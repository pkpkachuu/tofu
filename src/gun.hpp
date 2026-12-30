#pragma once
#include "combat.hpp"

//numbers to tune for the pistol
namespace gunTune {
constexpr int magSize = 8, startSpare = 16;
constexpr float dmg = 25.0f, range = 12.0f, lockRange = 8.0f, width = 0.4f, turnRate = 7.0f;
}

struct Gun {
    int mag = gunTune::magSize, spare = gunTune::startSpare;
    float flash = 0;//seconds of muzzle flash left
    bool loading = false, track = true;//track = turns to the nearest zombie until J/L is touched
};

//no walls between the two points
inline bool clearShot(const World& w, float x0, float y0, float x1, float y1) {
    float dx = x1 - x0, dy = y1 - y0, d = std::sqrt(dx * dx + dy * dy);
    for (float s = 0.3f; s < d - 0.3f; s += 0.1f) if (blocked(w, x0 + dx / d * s, y0 + dy / d * s, 0.02f)) return false;
    return true;
}

//returns true on the frame a shot goes off
inline bool gunTick(Gun& g, Fighter& h, std::vector<Foe>& foes, std::vector<Npc>& npcs, const CharacterAsset& ch,
                    Player& pl, const World& world, const std::string& grp, float dt, bool aiming, bool turning, bool fire) {
    g.flash = std::max(0.0f, g.flash - dt);
    if (g.loading && h.clip != findClip(ch, "reload")) {
        if (!h.clip && !h.dead) { int n = std::min(gunTune::magSize - g.mag, g.spare); g.mag += n; g.spare -= n; }//a bite midway cancels it
        g.loading = false;
    }
    if (!aiming || h.dead) { g.track = true; return false; }
    if (turning) g.track = false;
    if (g.track && h.pushT <= 0.0f) {
        float best = gunTune::lockRange, bx = 0, by = 0;
        for (const Foe& f : foes) {
            const Npc& n = npcs[f.npc];
            if (f.st == FoeState::Dead || n.room != grp) continue;
            float dx = n.x - pl.x, dy = n.y - pl.y, d = std::sqrt(dx * dx + dy * dy);
            if (d < best && clearShot(world, pl.x, pl.y, n.x, n.y)) { best = d; bx = dx; by = dy; }
        }
        if (best < gunTune::lockRange) {
            float a = std::atan2(by, bx) - pl.yaw;
            a = std::atan2(std::sin(a), std::cos(a));
            pl.yaw += std::max(-gunTune::turnRate * dt, std::min(gunTune::turnRate * dt, a));
        }
    }
    if (!fire || fighterBusy(h)) return false;
    if (g.mag == 0) {
        if (g.spare > 0) { h.clip = findClip(ch, "reload"); h.t = 0; h.len = h.clip ? h.clip->duration : 0; g.loading = h.clip != nullptr; }
        return false;
    }
    g.mag--; g.flash = 0.06f;
    h.clip = findClip(ch, "fire"); h.t = 0; h.len = h.clip ? h.clip->duration : 0;
    const float fx = std::cos(pl.yaw), fy = std::sin(pl.yaw);
    Foe* hit = nullptr; float near = gunTune::range;
    for (Foe& f : foes) {
        const Npc& n = npcs[f.npc];
        if (f.st == FoeState::Dead || n.room != grp) continue;
        float dx = n.x - pl.x, dy = n.y - pl.y, along = dx * fx + dy * fy, off = std::fabs(dx * fy - dy * fx);
        if (along > 0.1f && along < near && off < gunTune::width && clearShot(world, pl.x, pl.y, n.x, n.y)) { near = along; hit = &f; }
    }
    if (hit) {
        Npc& n = npcs[hit->npc];
        float dx = pl.x - n.x, dy = pl.y - n.y, d = std::max(1e-4f, std::sqrt(dx * dx + dy * dy));
        hit->hp -= gunTune::dmg;
        if (hit->hp <= 0.0f) foeSet(*hit, n, FoeState::Dead, "death");
        else foeSet(*hit, n, FoeState::Stun, hitClip(*hit, n, dx / d, dy / d));
    }
    return true;
}
