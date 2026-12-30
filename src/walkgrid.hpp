#pragma once
#include <vector>
#include <string>
#include <cstdio>
#include <cstdint>
#include <cmath>
#include <algorithm>
#include "game.hpp"
#include "room.hpp"
#include "stb_image.h"
#include "stb_image_write.h"

struct Grid {
    float x0, y0;//world corner of cell (0,0)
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
    for (int py = 0; py < cam.height; py += 4) {//step 4, every pixel would be overkill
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

//0 walkable, 1 blocked, 2 unseen
inline std::vector<uint8_t> classify(const Grid& g) {
    std::vector<uint8_t> c(g.floorHits.size());
    for (size_t i = 0; i < c.size(); i++) {
        if (g.obstHits[i] >= 3) c[i] = 1;
        else if (g.floorHits[i] >= 1) c[i] = 0;
        else c[i] = 2;
    }
    return c;
}

inline void writeMap(const char* path, const Grid& g, const std::vector<uint8_t>& c) {
    std::vector<uint8_t> rgb(c.size() * 3);
    for (size_t i = 0; i < c.size(); i++) {
        uint8_t r = 0, gr = 0, b = 0;
        if (c[i] == 0) { r = gr = b = 255; }//walkable
        else if (c[i] == 1) { r = 255; }//blocked
        rgb[i*3] = r; rgb[i*3+1] = gr; rgb[i*3+2] = b;
    }
    stbi_write_png(path, g.w, g.h, 3, rgb.data(), g.w * 3);
}

//png -> collision grid. green channel: white is high, red and black are low
inline GridMap loadMap(const std::string& path, float x0, float y0) {
    GridMap m;
    int w = 0, h = 0, ch = 0;
    stbi_uc* px = stbi_load(path.c_str(), &w, &h, &ch, 3);
    if (!px) { printf("map load failed: %s\n", path.c_str()); return m; }
    m.x0 = x0; m.y0 = y0; m.w = w; m.h = h;
    m.wall.resize((size_t)w * h);
    for (size_t i = 0; i < m.wall.size(); i++)
        m.wall[i] = px[i * 3 + 1] < 128;
    stbi_image_free(px);
    printf("map loaded: %s, %d x %d\n", path.c_str(), w, h);
    return m;
}
