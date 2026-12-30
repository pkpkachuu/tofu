#pragma once
#include <string>
#include "gun.hpp"
#include "dialogue.hpp"

//he is blind. everything he does comes from the last noise he heard
namespace bossTune {
constexpr float hp = 200, riseHp = 75, grabDmg = 25, fireDmg = 6;
constexpr float walk = 1.1f, hunt = 1.6f, rush = 4.4f, rushMad = 5.2f;
constexpr float hearRun = 6.5f, hearKnife = 4.0f, hearAll = 99.0f;
constexpr float touch = 1.0f, touchRush = 0.95f, fireR = 1.6f, fireMe = 1.0f, roar = 0.95f, powerUp = 10.0f, past = 1.8f;//how far he runs past the noise
}

struct BossSpot { float x, y; };
//where each pipe breaks, and where its flame hits the floor
inline constexpr BossSpot kPipe[4] = { {1.7f, 9.7f}, {3.4f, 9.5f}, {4.5f, 9.5f}, {12.5f, 7.0f} };
inline constexpr BossSpot kFlame[4] = { {2.3f, 8.2f}, {4.0f, 8.2f}, {5.1f, 8.2f}, {11.4f, 7.1f} };
inline const simd::float3 kPipeMark[4] = { {2.20f, 9.45f, 1.55f}, {3.50f, 9.45f, 1.30f}, {4.50f, 9.45f, 1.00f}, {12.60f, 6.90f, 1.30f} };//where the marker floats
inline constexpr BossSpot kCrates[2] = { {2.4f, 5.6f}, {10.0f, 3.7f} };
inline constexpr BossSpot kWay[7] = { {3.6f, 3.4f}, {7.6f, 2.0f}, {11.7f, 2.0f}, {11.8f, 5.4f}, {8.0f, 6.6f}, {5.8f, 6.3f}, {5.0f, 4.4f} };
inline constexpr BossSpot kHeal{ 12.3f, 2.3f }, kAmmo{ 2.5f, 4.3f }, kGen{ 9.8f, 7.6f }, kExit{ 11.4f, 9.4f };

enum class BossState { Listen, Stomp, Roar, Rush, Grab, Crash, Burn, Flinch, Down, Rise, Dead, Dance };

struct Boss {
    BossState st = BossState::Listen;
    float t = 0, hp = bossTune::hp, tx = 0, ty = 0, dx = 0, dy = 0, left = 0;
    float grabCool = 0, stepT = 0, fireT = 0, stuck = 0, spark = 0, noise = 0, power = 0;
    int burns = 0, way = 0, hits = 0;
    int aimAt = -2, tap = 0;//-2 nothing picked, 4 him, 0-3 a pipe
    int target = -1;//what the gun is on right now, for the marker
    bool wallDone = false, tankDone = false, dealt = false, hunting = false, risen = false;
    World own;//his copy of the map, smashed crates dont stop him anymore
    bool healTaken = false, ammoTaken = false, swung = false, pushed = false, intro = false;
};

inline void bossSet(Boss& b, Npc& n, BossState s, const char* clip) { b.st = s; b.t = 0; b.dealt = false; b.stuck = 0; n.freeze = false; npcPlay(n, clip); n.t = 0; }
inline bool bossUp(const Boss& b) { return b.st != BossState::Down && b.st != BossState::Rise && b.st != BossState::Dead && b.st != BossState::Dance; }
inline bool pipeBroken(const Story& s, int i) { return flagOf(s, "pipe" + std::to_string(i + 1)) != 0; }
inline bool pipeUsed(const Boss& b, int i) { return i < 3 ? b.wallDone : b.tankDone; }//the three on the wall share one line

inline void bossHear(Boss& b, Npc& n, float x, float y, float radius) {
    if (std::hypot(x - n.x, y - n.y) > radius) return;
    const bool loud = radius >= bossTune::hearAll;
    if (b.st == BossState::Roar && loud) { b.tx = x; b.ty = y; return; }
    if (b.st != BossState::Listen && b.st != BossState::Stomp) return;
    b.tx = x; b.ty = y;
    if (loud) bossSet(b, n, BossState::Roar, "roar");
    else { b.hunting = true; if (b.st == BossState::Listen) bossSet(b, n, BossState::Stomp, "stomp"); }
}

inline void bossClear(Boss& b, int c) {
    GridMap& m = b.own.map;
    const float x0 = c ? 8.8f : 1.2f, x1 = c ? 11.2f : 3.7f, y0 = c ? 2.5f : 4.4f, y1 = c ? 4.9f : 6.7f;
    for (int j = 0; j < m.h; j++) for (int i = 0; i < m.w; i++) {
        float x = m.x0 + (i + 0.5f) * 0.1f, y = m.y0 + (j + 0.5f) * 0.1f;
        if (x > x0 && x < x1 && y > y0 && y < y1) m.wall[(size_t)j * m.w + i] = 0;
    }
}

inline void bossHit(Boss& b, Npc& n, float dmg) {
    if (!bossUp(b)) return;
    if (b.burns < 2) { b.spark = 0.12f; return; }//hide is still too thick
    b.hp -= dmg;
    if (b.hp <= 0) { bossSet(b, n, b.risen ? BossState::Dead : BossState::Down, "death"); return; }
    if (++b.hits % 3 == 0 && b.st != BossState::Burn) bossSet(b, n, BossState::Flinch, "hitheavy");
}

struct BossIn { bool moving = false, running = false, aiming = false, shot = false; int side = 0; };//side: J +1, L -1

//his feet always go when he does
inline void bossMoves(Npc& n, const char* clip) { n.freeze = false; npcPlay(n, clip); }

inline void bossTick(Boss& b, Npc& n, Fighter& h, Gun& g, Story& s, const CharacterAsset& ch, Player& pl, const World& world, float dt, const BossIn& in) {
    using namespace bossTune;
    if (!b.own.map.valid()) b.own = world;
    b.t += dt; b.grabCool -= dt; b.spark -= dt; b.noise = std::max(0.0f, b.noise - dt * 1.5f);
    const Clip* push = findClip(ch, "push");
    auto flat = [&](float x, float y) { return std::hypot(pl.x - x, pl.y - y); };

    //noises he makes
    if (in.moving && in.running) { b.noise = std::max(b.noise, 0.6f); b.stepT -= dt; if (b.stepT <= 0) { b.stepT = 0.3f; bossHear(b, n, pl.x, pl.y, hearRun); } }
    const bool swungNow = h.swinging && h.swung, pushNow = h.clip && h.clip == push;
    if (pushNow && !b.pushed) { b.noise = 0.6f; bossHear(b, n, pl.x, pl.y, hearKnife); }
    b.pushed = pushNow;
    float px = std::cos(pl.yaw), py = std::sin(pl.yaw), toX = n.x - pl.x, toY = n.y - pl.y, dist = std::max(1e-3f, std::hypot(toX, toY));
    if (swungNow && !b.swung) {
        b.noise = 0.6f;
        if (dist < 1.35f && (toX * px + toY * py) / dist > 0.4f) bossHit(b, n, tune::cDmg);
        bossHear(b, n, pl.x, pl.y, hearKnife);
    }
    b.swung = swungNow;

    //what the gun points at
    auto open = [&](int i) { return !pipeBroken(s, i) && !pipeUsed(b, i); };
    auto bearing = [&](int i) {
        float a = std::atan2((i < 4 ? kPipe[i].y : n.y) - pl.y, (i < 4 ? kPipe[i].x : n.x) - pl.x) - pl.yaw;
        return std::atan2(std::sin(a), std::cos(a));
    };
    if (!in.aiming || h.dead) { b.aimAt = -2; b.target = -1; }
    else {
        //J and L step to the next target round from the current one
        if (in.side && in.side != b.tap) {
            int best = -1; float bd = 99;
            float from = b.target >= 0 ? bearing(b.target) : 0;
            for (int i = 0; i < 5; i++) {
                if (i == b.target || !(i < 4 ? open(i) : bossUp(b))) continue;
                float a = (bearing(i) - from) * in.side;
                while (a <= 0) a += 6.2832f;
                if (a < bd) { bd = a; best = i; }
            }
            if (best >= 0) b.aimAt = best;
        }
        if (b.aimAt >= 0 && !(b.aimAt < 4 ? open(b.aimAt) : bossUp(b))) b.aimAt = -2;
        b.target = b.aimAt;
        if (b.target < 0) {//nothing picked: a pipe if he stands where it would burn him, otherwise him
            b.target = bossUp(b) ? 4 : -1;
            if (bossUp(b)) for (int i = 0; i < 4; i++) if (open(i) && std::hypot(n.x - kFlame[i].x, n.y - kFlame[i].y) < fireR) { b.target = i; break; }
        }
        if (b.target >= 0 && h.pushT <= 0) pl.yaw += std::max(-gunTune::turnRate * dt, std::min(gunTune::turnRate * dt, bearing(b.target)));
    }
    b.tap = in.side;
    if (in.shot) {
        b.noise = 1.0f;
        auto off = [&](float x, float y, float& along) { float ax = x - pl.x, ay = y - pl.y; along = ax * px + ay * py; return std::fabs(ax * py - ay * px); };
        float al = 0, near = 20; int hit = -1;
        if (bossUp(b) && off(n.x, n.y, al) < 0.55f && al > 0) { near = al; hit = 9; }
        for (int i = 0; i < 4; i++) if (!pipeBroken(s, i) && off(kPipe[i].x, kPipe[i].y, al) < 0.4f && al > 0 && al < near) { near = al; hit = i; }
        if (b.target >= 0) { hit = b.target == 4 ? 9 : b.target; pl.yaw += bearing(b.target); }//what the marker is on is what gets hit
        if (hit == 9) bossHit(b, n, gunTune::dmg);
        else if (hit >= 0) s.flags["pipe" + std::to_string(hit + 1)] = 1;
        bossHear(b, n, pl.x, pl.y, hearAll);
    }

    //fire burns whoever walks into it
    bool hot = false;
    for (int i = 0; i < 4; i++) {
        if (!pipeBroken(s, i)) continue;
        if (flat(kFlame[i].x, kFlame[i].y) < fireMe) hot = true;
        if (bossUp(b) && b.st != BossState::Burn && !pipeUsed(b, i) && std::hypot(n.x - kFlame[i].x, n.y - kFlame[i].y) < fireR) {
            (i < 3 ? b.wallDone : b.tankDone) = true;
            b.burns++;
            bossSet(b, n, BossState::Burn, "burn");
        }
    }
    b.fireT = hot ? b.fireT + dt : 0;
    if (b.fireT > 0.5f && !h.dead) { b.fireT = 0; h.hp -= fireDmg; if (h.hp <= 0) heroHurt(h, ch, 0, 0, 1); }

    if (flagOf(s, "genOn")) b.power += dt;
    if (h.dead) { if (h.deadFor > 1.8f && bossUp(b)) bossSet(b, n, BossState::Dance, "dance"); if (b.st == BossState::Dance || bossUp(b)) return; }

    auto turn = [&](float x, float y, float rate) {
        float d = std::atan2(x, -y) - n.yaw; d = std::atan2(std::sin(d), std::cos(d));
        n.yaw += std::max(-rate * dt, std::min(rate * dt, d));
        return std::fabs(d);
    };
    auto go = [&](float x, float y, float v) {//returns how much of the step he really made
        Player tp{ n.x, n.y, 0 };
        moveSlide(b.own, tp, x * v * dt, y * v * dt, 0.45f);
        float m = std::hypot(tp.x - n.x, tp.y - n.y); n.x = tp.x; n.y = tp.y;
        return m / std::max(1e-5f, v * dt);
    };
    auto grabs = [&](float r) {
        if (b.grabCool > 0 || h.dead || dist > r || pushNow) return false;
        bossSet(b, n, BossState::Grab, "bite");
        return true;
    };
    const bool mad = b.burns >= 1;
    switch (b.st) {
    case BossState::Listen:
        if (grabs(touch)) break;
        if (b.t > (mad ? 2.6f : 3.6f)) { b.tx = kWay[b.way % 7].x; b.ty = kWay[b.way % 7].y; b.way++; b.hunting = false; bossSet(b, n, BossState::Stomp, "stomp"); }
        break;
    case BossState::Stomp: {
        bossMoves(n, "stomp");
        if (grabs(touch)) break;
        float x = b.tx - n.x, y = b.ty - n.y, d = std::hypot(x, y);
        if (d < 0.35f) { bossSet(b, n, BossState::Listen, "listen"); break; }
        float v = b.hunting ? hunt : walk;
        if (turn(x, y, 3.0f) < 0.9f && go(x / d, y / d, v) < 0.35f) b.stuck += dt;
        n.t += dt * (v / walk - 1.0f);
        if (b.stuck > 0.6f) bossSet(b, n, BossState::Listen, "listen");
        break; }
    case BossState::Roar: {
        float x = b.tx - n.x, y = b.ty - n.y, d = std::max(1e-3f, std::hypot(x, y));
        turn(x, y, 7.0f);
        n.t += dt * (roar - 1.0f + (mad ? 0.3f : 0.0f));//shorter once he is angry
        if (clipDone(n, dt * 1.7f)) { b.dx = x / d; b.dy = y / d; b.left = d + past; bossSet(b, n, BossState::Rush, "rush"); }
        break; }
    case BossState::Rush: {
        bossMoves(n, "rush");
        if (grabs(touchRush)) break;
        float v = mad ? rushMad : rush;
        turn(b.dx, b.dy, 9.0f);
        n.t += dt * (v / rush - 1.0f);
        b.left -= v * dt;
        if (go(b.dx, b.dy, v) < 0.6f) b.stuck += dt;
        if (b.stuck > 0.05f) {
            for (int c = 0; c < 2; c++) if (std::hypot(n.x - kCrates[c].x, n.y - kCrates[c].y) < 2.3f && !flagOf(s, c ? "cratesB" : "cratesA")) { s.flags[c ? "cratesB" : "cratesA"] = 1; bossClear(b, c); }
            bossSet(b, n, BossState::Crash, "crash");
        } else if (b.left <= 0) bossSet(b, n, BossState::Listen, "listen");
        break; }
    case BossState::Grab:
        turn(-toX, -toY, 6.0f);
        if (pushNow && !b.dealt) { b.grabCool = 1.5f; bossSet(b, n, BossState::Listen, "listen"); break; }
        if (!b.dealt && b.t >= tune::zHitAt) { b.dealt = true; if (dist < 1.6f) heroHurt(h, ch, grabDmg, -toX / dist, -toY / dist); }
        if (clipDone(n, dt)) { b.grabCool = 2.5f; bossSet(b, n, BossState::Listen, "listen"); }
        break;
    case BossState::Crash: case BossState::Burn: case BossState::Flinch:
        if (clipDone(n, dt)) bossSet(b, n, BossState::Listen, "listen");
        break;
    case BossState::Down: case BossState::Dead:
        if (!n.freeze && clipDone(n, dt)) { n.t = n.clip->duration - 0.002f; n.freeze = true; }
        if (b.st == BossState::Down && b.power > 2.0f) { b.st = BossState::Rise; b.t = 0; n.freeze = true; n.t = n.clip ? n.clip->duration - 0.002f : 0; }//the generator wakes him up again
        break;
    case BossState::Rise:
        n.t = std::max(0.0f, n.t - dt * 1.5f);//the fall backwards
        if (n.t <= 0) { b.hp = riseHp; b.risen = true; b.tx = pl.x; b.ty = pl.y; bossSet(b, n, BossState::Roar, "roar"); }
        break;
    case BossState::Dance: break;
    }
}

enum class BossUse { None, Heal, Ammo, Gen, Exit };
inline BossUse bossUse(const Boss& b, const Story& s, const Player& pl) {
    auto d = [&](BossSpot p) { return std::hypot(pl.x - p.x, pl.y - p.y); };
    if (!b.healTaken && d(kHeal) < 1.4f) return BossUse::Heal;
    if (!b.ammoTaken && d(kAmmo) < 1.2f) return BossUse::Ammo;
    if (!flagOf(s, "genOn") && d(kGen) < 0.9f) return BossUse::Gen;
    if (d(kExit) < 0.8f) return BossUse::Exit;
    return BossUse::None;
}
