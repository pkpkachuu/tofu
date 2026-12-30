#pragma once
#include <string>
#include <vector>
#include <set>
#include <map>
#include <cmath>
#include <fstream>
#include <algorithm>
#include <thread>
#include <nlohmann/json.hpp>
#include "stb_image.h"

//a room picture plus the things that can change in it (pipes, crates, power). stacked once when something changes, not every frame
struct RoomLayers {
    struct Img { int x = 0, y = 0, w = 0, h = 0; std::vector<uint8_t> px; };
    struct Layer { std::string name; bool add = false; Img img, broken; };
    struct Pack { std::vector<Layer> list; std::vector<uint8_t> base, done; std::set<std::string> doneOn; bool ready = false; };
    std::map<std::string, Pack> packs;//stays in memory, so switching cameras is quick
    std::string room;
    int w = 0, h = 0;
    std::set<std::string> on;

    static bool read(const std::string& p, int x, int y, Img& o) {
        int c = 0;
        stbi_uc* d = stbi_load(p.c_str(), &o.w, &o.h, &c, 4);
        if (!d) { printf("layer load failed: %s\n", p.c_str()); return false; }
        o.x = x; o.y = y; o.px.assign(d, d + (size_t)o.w * o.h * 4);
        stbi_image_free(d);
        return true;
    }

    //call with the freshly loaded picture. rooms without a _layers.json are left alone
    void load(const std::string& dir, const std::string& name, const uint8_t* px, int iw, int ih) {
        room = name;
        auto [it, fresh] = packs.try_emplace(name);
        if (!fresh) return;
        std::vector<Layer>& list = it->second.list;
        std::ifstream in(dir + "/" + name + "_layers.json");
        if (!in) return;
        nlohmann::json j = nlohmann::json::parse(in, nullptr, false);
        if (j.is_discarded()) { printf("%s_layers.json is broken\n", name.c_str()); return; }
        w = iw; h = ih; it->second.base.assign(px, px + (size_t)iw * ih * 4);
        for (auto& l : j["layers"]) {
            Layer L; L.name = l.value("name", ""); L.add = l.value("type", "") == "add";
            if (!read(dir + "/" + l.value("file", ""), l.value("x", 0), l.value("y", 0), L.img)) continue;
            if (L.add) read(dir + "/" + l.value("broken", ""), l.value("bx", 0), l.value("by", 0), L.broken);
            list.push_back(std::move(L));
        }
        printf("%s: %zu layers\n", name.c_str(), list.size());
    }

    static float lin(uint8_t v) {
        static const std::vector<float> t = [] { std::vector<float> a(256); for (int i = 0; i < 256; i++) { float x = i / 255.0f; a[i] = x <= 0.04045f ? x / 12.92f : std::pow((x + 0.055f) / 1.055f, 2.4f); } return a; }();
        return t[v];
    }
    static uint8_t srgb(float x) {
        static const std::vector<uint8_t> t = [] { std::vector<uint8_t> a(16385); for (int i = 0; i <= 16384; i++) { float x = i / 16384.0f; a[i] = (uint8_t)std::lround(255.0f * (x <= 0.0031308f ? x * 12.92f : 1.055f * std::pow(x, 1 / 2.4f) - 0.055f)); } return a; }();
        return t[(int)(std::clamp(x, 0.0f, 1.0f) * 16384.0f + 0.5f)];
    }

    //light adds up in linear, so everything is decoded first and encoded once at the end
    bool active() const { auto it = packs.find(room); return it != packs.end() && !it->second.list.empty(); }
    const std::vector<uint8_t>& stack() {
        Pack& p = packs[room];
        if (!p.ready || p.doneOn != on) { p.done = build(p.list, p.base); p.doneOn = on; p.ready = true; }
        return p.done;
    }
    std::vector<uint8_t> build(const std::vector<Layer>& list, const std::vector<uint8_t>& base) const {
        std::vector<uint8_t> out = base;
        std::vector<const Layer*> rep, add;
        for (const Layer& l : list) if (on.count(l.name)) (l.add ? add : rep).push_back(&l);
        if (rep.empty() && add.empty()) return out;
        auto at = [](const Img& i, int x, int y) -> const uint8_t* {
            return x < i.x || y < i.y || x >= i.x + i.w || y >= i.y + i.h ? nullptr : &i.px[((size_t)(y - i.y) * i.w + (x - i.x)) * 4];
        };
        lin(0); srgb(0);//fill the tables before the threads start
        auto rows = [&](int y0, int y1) {
        for (int y = y0; y < y1; y++) for (int x = 0; x < w; x++) {
            uint8_t* o = &out[((size_t)y * w + x) * 4];
            float c[3], a[8]; bool hit = false; size_t nr = std::min<size_t>(rep.size(), 8);
            for (int k = 0; k < 3; k++) c[k] = lin(o[k]);
            for (size_t r = 0; r < nr; r++) {
                const uint8_t* p = at(rep[r]->img, x, y);
                a[r] = p ? p[3] / 255.0f : 0.0f;
                if (a[r] > 0) { hit = true; for (int k = 0; k < 3; k++) c[k] += (lin(p[k]) - c[k]) * a[r]; }
            }
            for (const Layer* l : add) {
                const uint8_t* p = at(l->img, x, y);
                float v[3] = { p ? lin(p[0]) : 0, p ? lin(p[1]) : 0, p ? lin(p[2]) : 0 };
                if (hit) {
                    const uint8_t* b = at(l->broken, x, y);
                    for (size_t r = 0; r < nr; r++) if (a[r] > 0) for (int k = 0; k < 3; k++) v[k] += ((b ? lin(b[k]) : 0) - v[k]) * a[r];
                }
                if (p || hit) { hit = true; for (int k = 0; k < 3; k++) c[k] += v[k]; }
            }
            if (hit) for (int k = 0; k < 3; k++) o[k] = srgb(c[k]);
        }
        };
        std::vector<std::thread> th;
        const int n = 8;
        for (int i = 0; i < n; i++) th.emplace_back(rows, h * i / n, h * (i + 1) / n);
        for (auto& t : th) t.join();
        return out;
    }
};
