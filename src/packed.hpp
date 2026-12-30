#pragma once
#include <cmath>
#include <string>
#include <vector>
#include <cstdint>
#include <algorithm>
#include "stb_image.h"

//depth as a 2 channel png, high and low byte of a 16 bit log. 0 = nothing there. error is about a millimetre at 10 m
constexpr float kPackNear = 0.05f, kPackFar = 200.0f;

inline uint16_t packDepth(float z) {
    if (!(z > 0.0f) || !(z < kPackFar)) return 0;
    const float t = std::log(std::max(z, kPackNear) / kPackNear) / std::log(kPackFar / kPackNear);
    return (uint16_t)(1 + std::lround(t * 65534.0f));
}

inline bool loadPackedDepth(const std::string& path, int w, int h, std::vector<float>& out) {
    int pw = 0, ph = 0, n = 0;
    stbi_uc* px = stbi_load(path.c_str(), &pw, &ph, &n, 2);
    if (!px) return false;
    if (pw != w || ph != h) { stbi_image_free(px); return false; }
    static std::vector<float> table;
    if (table.empty()) {
        table.resize(65536);
        for (int i = 1; i < 65536; i++) table[(size_t)i] = kPackNear * std::exp((float)(i - 1) / 65534.0f * std::log(kPackFar / kPackNear));
    }
    out.resize((size_t)w * h);
    for (size_t i = 0; i < out.size(); i++) out[i] = table[(size_t)px[i * 2] << 8 | px[i * 2 + 1]];
    stbi_image_free(px);
    return true;
}
