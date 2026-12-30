#pragma once
#include <cmath>
#include <algorithm>
#include <vector>
#include "game.hpp"

//walks him to the bed before a talk with the cop. the bed only has one free side so its always the same spot
struct Stage { bool on = false, moved = false; float t = 0; std::vector<int> far; };//far = steps to the bed for every 10 cm square

constexpr float kTalkX = 1.85f, kTalkY = 3.1f, kBedX = 0.6f, kBedY = 1.7f;

inline int stageCell(float v) { return std::clamp((int)std::lround(v * 10.0f) + 10, 0, 79); }

//counts steps outwards from the talking spot, he just follows the numbers down
inline void stageMap(Stage& st, const World& w) {
    st.far.assign(80 * 80, 9999);
    std::vector<int> todo{ stageCell(kTalkY) * 80 + stageCell(kTalkX) };
    st.far[todo[0]] = 0;
    for (size_t i = 0; i < todo.size(); i++) {
        const int c = todo[i], cx = c % 80, cy = c / 80;
        const int nb[4][2] = { { cx + 1, cy }, { cx - 1, cy }, { cx, cy + 1 }, { cx, cy - 1 } };
        for (auto& n : nb) {
            if (n[0] < 0 || n[1] < 0 || n[0] > 79 || n[1] > 79) continue;
            const int k = n[1] * 80 + n[0];
            if (st.far[k] != 9999 || blocked(w, (n[0] - 10) * 0.1f, (n[1] - 10) * 0.1f, 0.2f)) continue;
            st.far[k] = st.far[c] + 1; todo.push_back(k);
        }
    }
}

//true once he stands there and looks at the cop
inline bool stageWalk(Stage& st, const World& w, Player& p, float dt) {
    if (st.far.empty()) stageMap(st, w);
    st.on = true; st.moved = false; st.t += dt;
    auto turn = [&](float x, float y) {
        float e = std::atan2(y - p.y, x - p.x) - p.yaw;
        e = std::atan2(std::sin(e), std::cos(e));
        p.yaw += std::clamp(e, -3.0f * dt, 3.0f * dt);
        return std::fabs(e);
    };
    bool there = std::hypot(kTalkX - p.x, kTalkY - p.y) < 0.12f;
    if (!there && st.t < 12.0f) {//after 12 s he talks from wherever he is
        float tx = kTalkX, ty = kTalkY;
        int cx = stageCell(p.x), cy = stageCell(p.y);
        for (int i = 0; i < 4; i++) {//aims a few squares ahead so the turns are smooth
            int bx = cx, by = cy;
            for (int y = std::max(cy - 1, 0); y <= std::min(cy + 1, 79); y++)
                for (int x = std::max(cx - 1, 0); x <= std::min(cx + 1, 79); x++)
                    if (st.far[y * 80 + x] < st.far[by * 80 + bx]) { bx = x; by = y; }
            cx = bx; cy = by;
        }
        if (st.far[cy * 80 + cx] > 1 && st.far[cy * 80 + cx] != 9999) { tx = (cx - 10) * 0.1f; ty = (cy - 10) * 0.1f; }
        if (turn(tx, ty) < 0.5f) {
            float ox = p.x, oy = p.y;
            moveSlide(w, p, std::cos(p.yaw) * 1.02f * dt, std::sin(p.yaw) * 1.02f * dt, 0.12f);//a bit slimmer so he doesnt snag on corners
            st.moved = std::hypot(p.x - ox, p.y - oy) > 0.2f * dt;
        }
        return false;
    }
    if (turn(kBedX, kBedY) > 0.05f) return false;
    st = Stage{};
    return true;
}
