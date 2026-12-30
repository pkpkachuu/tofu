#pragma once
#include <cmath>
#include <string>
#include <map>
#include <vector>
#include <algorithm>
#include "character.hpp"
#include "dialogue.hpp"
#include "game.hpp"

//what he does with his hands while he talks
struct Talk {
    std::string line;
    const Clip* clip = nullptr;
    float t = 0, wait = 0, walkT = 0;
    int n = 0;
    bool there = false, moved = false;//there = standing over dolores
};

constexpr float kGrabT = 2.1f;//his hand is on the card

inline const char* talkMove(const std::string& line, int n) {
    static const std::map<std::string, std::vector<const char*>> m = {
        { "cop_intro_2", { "talk2", "talk1" } }, { "cop_intro_6", { "talk1" } }, { "cop_intro_8", { "talk2" } },
        { "cop_intro_10", { "dismiss" } }, { "cop_intro_12", { "headshake" } },
        { "cop_plan_1", { "talk1" } }, { "cop_plan_3", { "talk2", "talk1" } }, { "cop_plan_4", { "headshake" } }, { "cop_plan_6", { "dismiss", "talk2" } },
        { "cop_gun_1", { "talk1" } }, { "ending_cop_2", { "dismiss" } },
        { "orderly_dead_2", { "pickup" } },
        { "terminal_note_1", { "talk2" } }, { "terminal_note_2", { "headshake" } },
        //the knife is out for these so only the head moves
        { "ward_not_yet_1", { "headshake" } }, { "need_card_1", { "headshake" } }, { "admin_not_yet_1", { "headshake" } }, { "card_low_1", { "headshake" } },
        { "firebay_not_yet_1", { "headshake" } }, { "firebay_intro_1", { "headshake" } }, { "exit_dead_1", { "headshake" } },
        { "power_choice_1", { "headshake" } }, { "ending_alone_1", { "headshake" } },
    };
    auto it = m.find(line);
    return it == m.end() || n >= (int)it->second.size() ? nullptr : it->second[(size_t)n];
}

inline bool grabbing(const Talk& k) { return k.clip && k.clip->name == "PickUp"; }
inline bool holdsCard(const Talk& k) { return grabbing(k) && k.t >= kGrabT; }

//nothing in his hands while he waves them around
inline bool handsFree(const Talk& k, const Story& s) {
    if (s.staging || (k.clip && k.clip->name != "HeadShake")) return true;
    return s.active && (s.curName.rfind("cop_", 0) == 0 || s.curName == "ending_cop" || s.curName == "terminal_note");
}

//goes and stands next to the body before he reaches down. x y yaw = the zombie, she lies about a metre behind that
inline void talkReach(Talk& k, const Story& s, const World& w, Player& p, float x, float y, float yaw, float scale, float dt) {
    k.moved = false;
    if (!s.active || s.curName != "orderly_dead") { k.there = false; k.walkT = 0; return; }
    if (k.there) return;
    k.walkT += dt;
    float best = 1e9f, sx = p.x, sy = p.y, bx = x, by = y;
    for (float ring : { 0.43f, 0.7f, 1.0f }) {//further away only if a wall is in the way
        for (float down : { 1.1f, 0.85f, 0.6f, 0.3f })
            for (int i = 0; i < 24; i++) {//closest free spot around her, better from the side
                const float cx = x - std::sin(yaw) * down * scale, cy = y + std::cos(yaw) * down * scale;
                const float a = i * 0.2618f, qx = cx + std::cos(a) * ring, qy = cy + std::sin(a) * ring;
                if (blocked(w, cx, cy, 0.03f) || blocked(w, qx, qy, 0.2f)) continue;
                const float c = std::hypot(qx - p.x, qy - p.y) + (std::fabs(std::sin(a - yaw)) > 0.75f ? 1.0f : 0.0f) + (1.1f - down) * 1.5f;
                if (c < best) { best = c; sx = qx; sy = qy; bx = cx; by = cy; }
            }
        if (best < 1e8f) break;
    }
    auto turn = [&](float want) {
        float e = want - p.yaw;
        e = std::atan2(std::sin(e), std::cos(e));
        p.yaw += std::clamp(e, -4.0f * dt, 4.0f * dt);
        return std::fabs(e);
    };
    if (k.walkT < 4.5f && std::hypot(sx - p.x, sy - p.y) > 0.06f) {
        if (turn(std::atan2(sy - p.y, sx - p.x)) < 0.6f) {
            const float ox = p.x, oy = p.y, d = std::min(1.02f * dt, std::hypot(sx - p.x, sy - p.y)), a = std::atan2(sy - p.y, sx - p.x);
            moveSlide(w, p, std::cos(a) * d, std::sin(a) * d, 0.12f);
            k.moved = std::hypot(p.x - ox, p.y - oy) > 0.2f * dt;
        }
        return;
    }
    if (turn(std::atan2(by - p.y, bx - p.x) + 0.2f) < 0.05f) k.there = true;//a bit left, he takes it with his right
}

//without voices the subtitle goes by its length
inline float lineTime(const Story& s) { return s.need > 0 ? s.need : 1.2f + 0.045f * (float)s.cur->lines[s.idx].text.size(); }

inline void talkTick(Talk& k, const CharacterAsset& ch, Story& s, bool free, float dt) {
    const std::string line = s.active ? s.curName + "_" + std::to_string(s.idx + 1) : "";
    if (line != k.line) {
        k.line = line; k.n = 0; k.wait = 0.1f;
        if (k.clip && !grabbing(k) && k.clip->duration - k.t > 1.0f) k.clip = nullptr;
    }
    if (!free) { k.clip = nullptr; return; }
    if (k.clip) {
        k.t += dt;
        if (grabbing(k) && s.active) s.need = std::max(lineTime(s), s.hold + k.clip->duration - k.t);//he gets to finish
        if (k.t >= k.clip->duration - 0.02f) { k.clip = nullptr; k.wait = 0.4f; }
        return;
    }
    if (line.empty() || (k.wait -= dt) > 0) return;
    if (line == "orderly_dead_2" && !k.there) return;
    const char* move = talkMove(line, k.n);
    const float left = lineTime(s) - s.hold;
    if (!move || (left < (k.n ? 2.2f : 0.8f) && line != "orderly_dead_2")) return;
    k.clip = findClip(ch, move); k.t = 0; k.n++;
}
