#pragma once
#include <vector>
#include <cmath>
#include "game.hpp"
#include "room.hpp"
struct Grid {
    float x0, y0;
    int w, h;
    std::vector<int> floorHits, obstHits;
};

inline Grid buildGrid(const RoomCamera& cam, const std::vector<float>& depth, float floorZ, Box area) {
    const float cell = 0.1f;
    Grid g;
    g.x0 = area.x0; g.y0 = area.y0;
    g.w = (int)((area.x1 - area.x0) / cell);
    g.h = (int)((area.y1 - area.y0) / cell);
    g.floorHits.assign((size_t)g.w * g.h, 0);
    g.obstHits.assign((size_t)g.w * g.h, 0);
    for (int py = 0; py < cam.height; py += 4) {
        for (int px = 0; px < cam.width; px += 4) {
            float d = depth[(size_t)py * cam.width + px];
            if (!(d > 0.0f)) continue;//void pixels
            simd::float3 p = unprojectPixel(cam, (float)px, (float)py, d);
            int cx = (int)std::floor((p.x - g.x0) / cell);
            int cy = (int)std::floor((p.y - g.y0) / cell);
            if (cx < 0 || cx >= g.w || cy < 0 || cy >= g.h) continue;
            float h = p.z - floorZ;
            if (h < 0.1f) g.floorHits[(size_t)cy * g.w + cx]++;
            else if (h < 1.5f) g.obstHits[(size_t)cy * g.w + cx]++;
        }
    }
    return g;
}
inline float estimateFloorZ(const RoomCamera& cam, const std::vector<float>& depth) {
    const float lo = -3.0f, binSz = 0.05f;
    const int nb = 120;
    std::vector<int> bins(nb, 0);
    for (int py = 0; py < cam.height; py += 4)
        for (int px = 0; px < cam.width; px += 4) {
            float d = depth[(size_t)py * cam.width + px];
            if (!(d > 0.0f)) continue;
            simd::float3 p = unprojectPixel(cam, (float)px, (float)py, d);
            int b = (int)std::floor((p.z - lo) / binSz);
            if (b >= 0 && b < nb) bins[b]++;
        }
    int best = (int)(std::max_element(bins.begin(), bins.end()) - bins.begin());
    return lo + (best + 0.5f) * binSz;
}