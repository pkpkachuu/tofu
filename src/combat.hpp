#pragma once
#include <vector>
#include <cmath>
#include <algorithm>
#include "npc.hpp"
#include "game.hpp"

//all the numbers to tune are here
namespace tune {
constexpr float shReach = 1.3f, shBack = 0.8f, shTime = 0.5f, shWait = 1.5f;//shove: reach, how far they fly, over how long, cooldown
constexpr float zHp = 100.0f, zSpeed = 0.9f, zAggro = 5.0f, zReach = 0.78f, zDmg = 15.0f, zHitAt = 0.55f, zStun = 0.6f, zCool = 0.7f;
constexpr float cHp = 100.0f, cReach = 1.1f, cDmg = 10.0f, cHitAt = 0.3f, cAtkTime = 0.85f, cHurtTime = 0.8f, cGrip = 0.25f;
}

struct Fighter {
    float hp = tune::cHp;
    bool dead = false, told = false, swinging = false, swung = false;
    const Clip* clip = nullptr;
    float t = 0, len = 0, deadFor = 0;
    float px = 0, py = 0, pushT = 0;//knockback direction and time left
    bool wantShove = false, shoved = false, canShove = false;
    float shoveCool = 0;
    float gripT = 0;//held in the bite this long before he tears loose
};

enum class FoeState { Idle, Chase, Attack, Cool, Stun, Dead, Dance };

struct Foe {
    float px = 0, py = 0, pushT = 0;//flying back from a shove
    size_t npc = 0;
    float hp = tune::zHp, t = 0, sx = 0, sy = 0;
    FoeState st = FoeState::Idle;
    bool dealt = false;
    bool awake = false;//ambush ones always come for him, no matter how far
};

inline bool fighterBusy(const Fighter& f) { return f.dead || f.clip != nullptr; }

inline float poseTime(const Fighter& f) {
    float last = f.clip ? std::max(0.0f, f.clip->duration - 0.001f) : 0.0f;
    return std::min(f.t, last);
}

inline Foe makeFoe(const Npc& n, size_t idx) {
    Foe f; f.npc = idx; f.sx = n.x; f.sy = n.y;
    return f;
}

inline void faceTo(Npc& n, float dx, float dy, float dt) {
    if (dx * dx + dy * dy < 1e-6f) return;
    const float turnRate = 5.0f;//rad per second, so he turns instead of snapping
    float want = std::atan2(dx, -dy);//model front is -y
    float d = want - n.yaw;
    while (d > 3.14159265f) d -= 6.2831853f;
    while (d < -3.14159265f) d += 6.2831853f;
    float step = turnRate * dt;
    n.yaw += std::max(-step, std::min(step, d));
}

inline void heroHurt(Fighter& h, const CharacterAsset& ch, float dmg, float dirx, float diry) {
    if (h.dead) return;
    h.hp -= dmg;
    h.swinging = false;
    h.t = 0;
    if (h.hp <= 0.0f) {
        h.hp = 0.0f; h.dead = true; h.deadFor = 0; h.pushT = 0;
        h.clip = findClip(ch, "death");
        h.len = h.clip ? h.clip->duration : 0;
    } else {
        h.px = dirx; h.py = diry; h.gripT = tune::cGrip; h.pushT = 0.4f;//the react clip steps back exactly this far
        h.clip = findClip(ch, "react");
        h.len = h.clip ? h.clip->duration : tune::cHurtTime;
    }
}

//true on the last frame before a clip would wrap back to its start
inline bool clipDone(const Npc& n, float dt) { return !n.clip || n.t + dt >= n.clip->duration - 0.001f; }

//which reaction fits: where it came from, how hurt it is, and if it was mid bite
inline const char* hitClip(const Foe& f, const Npc& n, float tox, float toy) {
    float front = tox * std::sin(n.yaw) - toy * std::cos(n.yaw);
    float left = tox * std::cos(n.yaw) + toy * std::sin(n.yaw);
    if (front < 0.6f) return left > 0 ? "hitsidel" : "hitsider";
    if (f.hp <= 25.0f) return "stagger";
    if (f.st == FoeState::Attack) return "hitheavy";
    static int turn = 0;
    return (turn++ & 1) ? "hitfront" : "hitlight";
}

inline void foeSet(Foe& f, Npc& n, FoeState s, const char* clip) {
    f.st = s; f.t = 0; f.dealt = false; f.pushT = 0;
    if (clip) npcPlay(n, clip);
    n.t = 0;
}

inline void resetCombat(Fighter& h, std::vector<Foe>& foes, std::vector<Npc>& npcs) {
    h = Fighter{};
    for (Foe& f : foes) {
        if (f.st == FoeState::Dead) continue;//the ones he killed stay dead
        Npc& n = npcs[f.npc];
        n.x = f.sx; n.y = f.sy; n.freeze = false;
        f.hp = tune::zHp;
        foeSet(f, n, f.awake ? FoeState::Cool : FoeState::Idle, "idle");
        if (f.awake) f.t = -1.3f;//gives him a second to get going
    }
}

inline void combatTick(Fighter& h, std::vector<Foe>& foes, std::vector<Npc>& npcs, const CharacterAsset& ch,
                       Player& pl, const World& world, const std::string& grp, float dt, bool wantAttack) {
    //hero clock
    if (h.clip) {
        h.t += dt;
        if (!h.dead && h.t >= h.len) {
            h.clip = nullptr; h.swinging = false;
        }
    }
    if (h.dead) h.deadFor += dt;
    if (h.pushT > 0.0f && !h.dead) {
        //turns to whoever is biting him
        float d = std::atan2(-h.py, -h.px) - pl.yaw;
        d = std::atan2(std::sin(d), std::cos(d));
        pl.yaw += std::max(-9.0f * dt, std::min(9.0f * dt, d));
        if (h.gripT > 0.0f) h.gripT -= dt;
        else {
            float k = h.pushT / 0.4f;
            moveSlide(world, pl, h.px * 2.0f * k * dt, h.py * 2.0f * k * dt, 0.2f);
            h.pushT -= dt;
        }
    }
    if (wantAttack && !h.dead && !h.clip) {
        h.clip = findClip(ch, "slash");
        if (h.clip) { h.t = 0; h.len = tune::cAtkTime; h.swinging = true; h.swung = false; }
    }
    //shove, also works in the middle of a bite or a reload
    const Clip* pushClip = findClip(ch, "push");
    h.shoveCool = std::max(0.0f, h.shoveCool - dt);
    Foe* close = nullptr; float cd = tune::shReach;
    for (Foe& f : foes) {
        const Npc& n = npcs[f.npc];
        float d = std::hypot(n.x - pl.x, n.y - pl.y);
        if (f.st != FoeState::Dead && n.room == grp && d < cd) { cd = d; close = &f; }
    }
    bool freeHands = !h.clip || h.clip == findClip(ch, "react") || h.clip == findClip(ch, "reload");
    h.canShove = close && pushClip && !h.dead && h.shoveCool <= 0 && freeHands;
    if (h.wantShove && pushClip && !h.dead && h.shoveCool <= 0 && freeHands) {
        h.clip = pushClip; h.t = 0; h.len = pushClip->duration;
        h.swinging = false; h.shoved = false; h.pushT = h.gripT = 0;
        h.shoveCool = tune::shWait;
    }
    h.wantShove = false;
    if (h.clip && h.clip == pushClip) {
        if (close && h.t < 0.15f) {//squares up to the closest one
            float a = std::atan2(npcs[close->npc].y - pl.y, npcs[close->npc].x - pl.x) - pl.yaw;
            a = std::atan2(std::sin(a), std::cos(a));
            pl.yaw += std::max(-22.0f * dt, std::min(22.0f * dt, a));
        }
        if (!h.shoved && h.t >= 0.13f) {
            h.shoved = true;
            for (Foe& f : foes) {
                Npc& n = npcs[f.npc];
                float dx = n.x - pl.x, dy = n.y - pl.y, d = std::hypot(dx, dy);
                if (f.st == FoeState::Dead || n.room != grp || d > tune::shReach || d < 1e-4f) continue;
                if ((dx * std::cos(pl.yaw) + dy * std::sin(pl.yaw)) / d < 0.0f) continue;//everyone in front of him
                foeSet(f, n, FoeState::Stun, "shoved");
                n.yaw = std::atan2(-dx, dy);
                f.px = dx / d; f.py = dy / d; f.pushT = tune::shTime;
            }
        }
    }
    const float fx = std::cos(pl.yaw), fy = std::sin(pl.yaw);//where the player faces
    //the scalpel lands once, partway through the swing
    if (h.swinging && !h.swung && h.t >= tune::cHitAt) {
        h.swung = true;
        for (Foe& f : foes) {
            Npc& n = npcs[f.npc];
            if (f.st == FoeState::Dead || n.room != grp) continue;
            float dx = n.x - pl.x, dy = n.y - pl.y, d = std::sqrt(dx * dx + dy * dy);
            if (d > tune::cReach || d < 1e-4f) continue;
            if ((dx * fx + dy * fy) / d < 0.5f) continue;//only in front, about 60 degrees each side
            f.hp -= tune::cDmg;
            if (f.hp <= 0.0f) { foeSet(f, n, FoeState::Dead, "death"); }
            else {
                foeSet(f, n, FoeState::Stun, hitClip(f, n, -dx / d, -dy / d));//no shove, the clip does the reacting
            }
        }
    }
    //zombies
    for (Foe& f : foes) {
        Npc& n = npcs[f.npc];
        if (n.room != grp) continue;
        float dx = pl.x - n.x, dy = pl.y - n.y, d = std::sqrt(dx * dx + dy * dy);
        f.t += dt;
        switch (f.st) {
        case FoeState::Idle:
            if (!h.dead && d < tune::zAggro) foeSet(f, n, FoeState::Chase, "walk");
            else if (h.dead && h.deadFor > 1.8f && findClip(n.actor->asset, "dance")) foeSet(f, n, FoeState::Dance, "dance");//party time
            break;
        case FoeState::Chase: {
            if (h.dead) { foeSet(f, n, FoeState::Idle, "idle"); break; }
            faceTo(n, dx, dy, dt);
            for (const Foe& o : foes) {//crowd, dont stand inside each other
                const Npc& m = npcs[o.npc];
                if (&o == &f || o.st == FoeState::Dead || m.room != n.room) continue;
                float ox = n.x - m.x, oy = n.y - m.y, od = std::sqrt(ox * ox + oy * oy);
                if (od > 0.6f) continue;
                if (od < 0.01f) { ox = 1; oy = 0; od = 1; }
                Player sp{ n.x, n.y, 0 };
                moveSlide(world, sp, ox / od * 1.2f * dt, oy / od * 1.2f * dt, 0.25f);
                n.x = sp.x; n.y = sp.y;
            }
            if (d < tune::zReach) {
                bool taken = h.pushT > 0.0f;//one bite at a time
                for (const Foe& o : foes) if (&o != &f && o.st == FoeState::Attack && npcs[o.npc].room == n.room) taken = true;
                if (!taken) foeSet(f, n, FoeState::Attack, "bite");
                break;
            }
            Player tp{ n.x, n.y, 0 };
            moveSlide(world, tp, dx / d * tune::zSpeed * dt, dy / d * tune::zSpeed * dt, 0.25f);
            n.x = tp.x; n.y = tp.y;
            break; }
        case FoeState::Attack: {
            faceTo(n, dx, dy, dt);
            if (!f.dealt && f.t >= tune::zHitAt) {
                f.dealt = true;
                if (d <= tune::zReach + 0.3f && !(h.clip && h.clip == pushClip)) heroHurt(h, ch, tune::zDmg, dx / d, dy / d);
            }
            if (clipDone(n, dt)) foeSet(f, n, FoeState::Cool, "idle");
            break; }
        case FoeState::Cool:
            faceTo(n, dx, dy, dt);
            if (f.t >= tune::zCool) foeSet(f, n, h.dead ? FoeState::Idle : FoeState::Chase, h.dead ? "idle" : "walk");
            break;
        case FoeState::Dance: break;
        case FoeState::Stun:
            if (f.pushT > 0.0f) {
                float k = 2.0f * tune::shBack / tune::shTime * (f.pushT / tune::shTime);
                Player tp{ n.x, n.y, 0 };
                moveSlide(world, tp, f.px * k * dt, f.py * k * dt, 0.25f);
                n.x = tp.x; n.y = tp.y;
                f.pushT -= dt;
            }
            if (!clipDone(n, dt)) break;
            if (n.clip && n.clip == findClip(n.actor->asset, "stagger") && findClip(n.actor->asset, "recover")) foeSet(f, n, FoeState::Stun, "recover");
            else foeSet(f, n, FoeState::Chase, "walk");
            break;
        case FoeState::Dead:
            if (n.clip && !n.freeze && clipDone(n, dt)) { n.t = n.clip->duration - 0.002f; n.freeze = true; }
            break;
        }
    }
}
