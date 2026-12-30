#pragma once
#include <vector>
#include "room.hpp"
#include "boss.hpp"

//which part of the picture is on screen. 1 = all of it
struct BayView { float x = 960, y = 540, zoom = 1; };

inline bool bayPixel(const RoomCamera& c, float x, float y, float z, simd::float2& q) {
    auto row = [&](int r) { return c.view.columns[0][r] * x + c.view.columns[1][r] * y + c.view.columns[2][r] * z + c.view.columns[3][r]; };
    if (-row(2) < 0.5f) return false;
    q = projectToPixel(c, simd::float3{ x, y, z });
    return true;
}

inline BayView bayFit(const RoomCamera& c, const std::vector<simd::float3>& pts, float maxZoom) {
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (const simd::float3& p : pts) {
        simd::float2 q;
        if (!bayPixel(c, p.x, p.y, p.z, q)) continue;
        q.x = std::clamp(q.x, 0.0f, (float)c.width); q.y = std::clamp(q.y, 0.0f, (float)c.height);
        x0 = std::min(x0, q.x); x1 = std::max(x1, q.x); y0 = std::min(y0, q.y); y1 = std::max(y1, q.y);
    }
    BayView v{ c.width * 0.5f, c.height * 0.5f, 1 };
    if (x1 < x0) return v;
    v.zoom = std::clamp(std::min(c.width / (x1 - x0 + 300.0f), c.height / (y1 - y0 + 200.0f)), 1.0f, maxZoom);
    const float hw = c.width * 0.5f / v.zoom, hh = c.height * 0.5f / v.zoom;//never shows past the edge of the picture
    v.x = std::clamp((x0 + x1) * 0.5f, hw, c.width - hw);
    v.y = std::clamp((y0 + y1) * 0.5f, hh, c.height - hh);
    return v;
}

//true while the camera should look at the target instead of him. a moment after a shot it goes back so he can see where to run
inline bool bayLooks(const Boss& b, bool aiming) {
    if (!aiming || b.target < 0 || b.target > 3) return false;
    return b.st != BossState::Rush && b.st != BossState::Grab && !(b.st == BossState::Roar && b.t > 0.5f);
}
inline const char* bayCam(int pipe) { return pipe < 3 ? "FIREBAY-A" : "FIREBAY-B"; }//the shot that shows this pipe best

inline BayView bayWant(const RoomCamera& c, const Boss& b, const Npc& n, const Story& s, float px, float py, float fz, bool aiming) {
    std::vector<simd::float3> p;
    auto body = [&](float x, float y, float h) { p.push_back(simd::float3{ x, y, fz }); p.push_back(simd::float3{ x, y, fz + h }); };
    if (bayLooks(b, aiming)) {
        const BossSpot f = kFlame[b.target];
        p.push_back(kPipeMark[b.target]);
        p.push_back(simd::float3{ f.x, f.y, fz });
        if (std::hypot(n.x - f.x, n.y - f.y) < 3.5f) body(n.x, n.y, 2.4f);
        if (std::hypot(px - f.x, py - f.y) < 3.0f) body(px, py, 1.8f);
        return bayFit(c, p, 2.0f);
    }
    body(px, py, 1.8f);
    if (b.st != BossState::Dead) body(n.x, n.y, 2.4f);
    for (int i = 0; i < 4; i++)//a fire he can still use stays in the picture
        if (pipeBroken(s, i) && !pipeUsed(b, i) && std::hypot(px - kFlame[i].x, py - kFlame[i].y) < 3.5f) p.push_back(simd::float3{ kFlame[i].x, kFlame[i].y, fz + 0.5f });
    return bayFit(c, p, 1.6f);
}

//world point -> text coordinates, kept inside the edges so it points the way when its off screen
inline bool bayText(const RoomCamera& c, const BayView& v, simd::float3 at, float w, float h, simd::float2& q) {
    if (!bayPixel(c, at.x, at.y, at.z, q)) return false;
    q.x = (q.x / c.width * v.zoom - std::clamp(v.x / c.width * v.zoom - 0.5f, 0.0f, v.zoom - 1)) * w;
    q.y = (q.y / c.height * v.zoom - std::clamp(v.y / c.height * v.zoom - 0.5f, 0.0f, v.zoom - 1)) * h;
    q.x = std::clamp(q.x, 45.0f, w - 45); q.y = std::clamp(q.y, 20.0f, h - 60);
    return true;
}
