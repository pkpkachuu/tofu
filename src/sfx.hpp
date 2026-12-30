#pragma once
#include <vector>
#include "audio.hpp"
#include "room.hpp"
#include "boss.hpp"
#include "bag.hpp"
#include "ambush.hpp"

//listens to the game from outside: remembers how things were last frame and plays a sound when something changed
struct SfxIn {
    Story& story; const Fighter& hero; const CharacterAsset& ch; const Gun& gun; const Ambush& amb; const Boss& boss;
    const std::vector<Foe>& foes; const std::vector<Npc>& npcs; const Bag& bag; const Player& pl; const RoomCamera& cam;
    std::string grp; const char* door; int card; float dt; bool ended;
};

struct Sfx {
    bool fresh = true;
    float flash = 0, hp = 0, x = 0, y = 0, walked = 0, wrong = 0, bx = 0, by = 0, bwalk = 0, sniff = 0, beep = 0, late = -1, flashT = 0;
    bool loading = false, dead = false, door = false, gen = false, power = false;
    const Clip* clip = nullptr;
    int herbs = 0, ammo = 0, card = 0, pipes = 0, crates = 0;
    size_t typed = 0;
    BossState bs = BossState::Listen;
    std::vector<FoeState> fs;
    std::vector<float> groan;
    std::vector<float> zx, zy, zwalk;//per zombie, for the feet
    std::vector<char> seen;
    int calls = 0;
    const Clip* bclip = nullptr;
    std::string line;
};

inline void sfxTick(Sfx& s, Audio& a, const SfxIn& in, const std::string& voiceDir) {
    //voice line for whatever subtitle is up, the subtitle waits for it
    std::string line = in.story.active ? in.story.curName + "_" + std::to_string(in.story.idx + 1) : "";
    if (line != s.line) {
        s.line = line;
        in.story.need = 0;
        if (line.empty()) a.say("");
        else {
            float len = a.say(voiceDir + "/" + line + ".wav");
            if (len > 0) in.story.need = len + 0.35f;
            const DlgLine& l = in.story.cur->lines[in.story.idx];
            if (l.text == "(sirens)") { a.play("sirens", 0.8f); in.story.need = 3.2f; }
        }
    }
    const bool bay = in.grp == "firebay";
    const int pipes = flagOf(in.story, "pipe1") + flagOf(in.story, "pipe2") + flagOf(in.story, "pipe3") + flagOf(in.story, "pipe4");
    const int crates = flagOf(in.story, "cratesA") + flagOf(in.story, "cratesB");
    const bool gen = flagOf(in.story, "genOn") != 0;
    bool party = false;
    for (const Foe& f : in.foes) party |= f.st == FoeState::Dance && in.npcs[f.npc].room == in.grp;
    party |= bay && in.boss.st == BossState::Dance;
    a.loop("loop_ward", in.grp == "101" ? 0.5f : 0); a.loop("loop_hall", in.grp == "hall" ? 0.6f : 0);
    a.loop("loop_office", in.grp == "admin" ? 0.6f : 0); a.loop("loop_bay", bay ? 0.6f : 0);
    a.loop("loop_fire", bay && pipes > 0 ? 0.6f : 0); a.loop("loop_generator", bay && gen ? 0.35f : 0);
    a.loop("loop_party", party ? 0.8f : 0);
    a.wet = in.grp == "hall" ? 0.4f : bay ? 0.55f : 0.16f;

    auto where = [&](float x, float y, float& vol, float& pan) {//quieter with distance, left or right by where he is on screen
        float d = std::hypot(x - in.pl.x, y - in.pl.y);
        vol = 1.0f / (1.0f + 0.22f * d); pan = 0;
        simd::float2 q = projectToPixel(in.cam, simd::float3{ x, y, 1.0f });
        if (q.x == q.x) pan = std::clamp((q.x / (float)in.cam.width - 0.5f) * 1.2f, -0.7f, 0.7f);
    };
    const bool jump = s.fresh || s.fs.size() > in.foes.size();
    if (!jump && in.dt > 0) {
        if (in.gun.flash > s.flash) a.play("shot", 0.9f);
        if (in.gun.loading && !s.loading) a.play("reload", 0.8f);
        if (in.hero.clip && in.hero.clip != s.clip) {
            if (in.hero.clip == findClip(in.ch, "slash")) a.play("slash", 0.7f);
            if (in.hero.clip == findClip(in.ch, "push")) a.play("push", 0.7f);
        }
        if (in.hero.dead && !s.dead) { a.play("hero_death", 0.9f); s.late = 0.9f; }
        else if (in.hero.hp < s.hp) a.play("hurt", 0.8f);
        if (s.late > 0 && (s.late -= in.dt) <= 0) a.play("died", 0.8f);
        const float d = std::hypot(in.pl.x - s.x, in.pl.y - s.y);
        if (d < 0.4f) s.walked += d;//a bigger jump is a room change
        if (s.walked > (d > 1.8f * in.dt ? 1.05f : 0.6f)) { s.walked = 0; a.play("step", d > 1.8f * in.dt ? 0.75f : 0.45f); }
        if (in.door && !s.door) a.play(std::string(in.door) == "office" ? "door_wood" : "door_slide", 0.8f);
        if (in.bag.herbs > s.herbs) a.play("pickup", 0.9f);
        if (in.bag.herbs < s.herbs && in.hero.hp > s.hp) a.play("herb", 0.9f);
        if (in.gun.mag + in.gun.spare > s.ammo) a.play("pickup", 0.9f);
        if (in.card > s.card) a.play(in.card == 2 ? "granted" : "pickup", 0.9f);
        if (in.amb.pc && in.amb.typed.size() != s.typed) a.play("key", 0.7f);
        if (in.amb.wrong > s.wrong) a.play("denied", 0.9f);
        if (pipes > s.pipes) a.play("pipe_burst", 0.9f);
        if (crates > s.crates) a.play("crash", 1.0f);
        if (gen && !s.gen) a.play("generator_start", 0.9f);
        const bool power = in.boss.power >= bossTune::powerUp;
        if (power && !s.power) a.play("power_on", 0.9f);
        s.power = power;
        if (in.grp == "101" && (s.beep += in.dt) > 1.15f) { s.beep = 0; a.play("monitor", 0.35f, -0.2f); }

        for (size_t i = 0; i < in.foes.size(); i++) {
            const Foe& f = in.foes[i]; const Npc& n = in.npcs[f.npc];
            if (n.room != in.grp || i >= s.fs.size()) continue;
            float v, p; where(n.x, n.y, v, p);
            if (f.st != s.fs[i]) {
                if (f.st == FoeState::Attack) { a.play("zombie_lunge", v, p); a.play("zombie_bite", v * 0.8f, p); s.groan[i] = 2.5f; }
                if (f.st == FoeState::Dead) { a.play("flesh", v, p); a.play("zombie_death", v, p); }
                if (f.st == FoeState::Chase && !s.seen[i]) { s.seen[i] = 1; if (i > 0) a.play("zombie_notice", std::min(1.0f, v * 1.3f), p); else s.calls = 0; s.groan[i] = i == 0 ? 1.2f : 3.5f; }
                if (f.st == FoeState::Idle) s.seen[i] = 0;
            }
            if (f.st == FoeState::Stun && f.t <= in.dt * 1.5f && n.clip != findClip(n.actor->asset, "recover")) { if (f.pushT <= 0) a.play("flesh", v, p); a.play(f.pushT > 0 ? "zombie_pushed" : "zombie_hit", v * 0.9f, p); }
            if (f.st == FoeState::Dead && f.t >= 1.1f && f.t - in.dt < 1.1f) a.play("body_fall", v, p);
            const float m = std::hypot(n.x - s.zx[i], n.y - s.zy[i]);
            s.zx[i] = n.x; s.zy[i] = n.y;
            if (f.st == FoeState::Chase && m < 0.2f && (s.zwalk[i] += m) > 0.7f) { s.zwalk[i] = 0; a.play("zombie_drag", v * 0.8f, p); }
            if ((f.st == FoeState::Idle || f.st == FoeState::Chase || f.st == FoeState::Cool) && (s.groan[i] -= in.dt) <= 0) {
                const bool name = i == 0 && f.st != FoeState::Idle && s.calls++ % 2 == 0;//dolores (first one) still knows who he is
                a.play(f.st == FoeState::Idle ? "zombie_breath" : name ? "dolores" : "zombie_groan", name ? std::min(1.0f, v * 1.6f) : v * 0.8f, p);
                s.groan[i] = 2.8f + (float)(std::rand() % 100) * 0.03f;
            }
        }
        if (bay) for (const Npc& n : in.npcs) if (n.name == "boss") {
            float v, p; where(n.x, n.y, v, p);
            const BossState b = in.boss.st;
            if (b != s.bs) {
                if (b == BossState::Roar) a.play("boss_roar", std::min(1.0f, v * 1.4f), p);
                if (b == BossState::Grab) a.play("boss_grab", 1.0f, p);
                if (b == BossState::Crash) a.play("crash", v, p);
                if (b == BossState::Burn) a.play("boss_burn", 1.0f, p);
                if (b == BossState::Flinch) { a.play("flesh", v, p); a.play("boss_flinch", v, p); }
                if (b == BossState::Down || b == BossState::Dead) { a.play("boss_down", 0.9f, p); a.play("boss_fall", 0.8f, p); }
                if (b == BossState::Rise) a.play("boss_rise", 1.0f, p);
                if (b == BossState::Listen) s.sniff = 0.4f;
                if (b == BossState::Stomp) s.sniff = 0.6f;
            }
            if (b == BossState::Listen && (s.sniff -= in.dt) <= 0) { a.play("boss_sniff", v, p); s.sniff = 2.4f; }
            if (b == BossState::Stomp && (s.sniff -= in.dt) <= 0) { a.play("boss_growl", v, p); s.sniff = 3.2f; }//heard something
            const float m = std::hypot(n.x - s.bx, n.y - s.by);
            if (m < 0.4f) s.bwalk += m;
            if (s.bwalk > (b == BossState::Rush ? 1.3f : 0.85f)) { s.bwalk = 0; a.play("boss_step", v * (b == BossState::Rush ? 1.0f : 0.75f), p); }
            s.bx = n.x; s.by = n.y;
        }
    }
    if (in.dt <= 0 && !s.fresh) return;
    s.fresh = false;
    s.flash = in.gun.flash; s.loading = in.gun.loading; s.clip = in.hero.clip; s.dead = in.hero.dead; s.hp = in.hero.hp;
    s.x = in.pl.x; s.y = in.pl.y; s.door = in.door != nullptr; s.herbs = in.bag.herbs; s.ammo = in.gun.mag + in.gun.spare;
    s.card = in.card; s.typed = in.amb.typed.size(); s.wrong = in.amb.wrong; s.pipes = pipes; s.crates = crates; s.gen = gen; s.bs = in.boss.st;
    s.fs.clear();
    for (const Foe& f : in.foes) s.fs.push_back(f.st);
    s.zx.resize(s.fs.size()); s.zy.resize(s.fs.size()); s.zwalk.resize(s.fs.size()); s.seen.resize(s.fs.size());
    while (s.groan.size() < s.fs.size()) s.groan.push_back(0.5f + (float)(std::rand() % 100) * 0.02f);
}
