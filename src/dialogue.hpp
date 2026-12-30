#pragma once
#include <string>
#include <vector>
#include <map>
#include <fstream>
#include <algorithm>
#include <cstdio>
#include <nlohmann/json.hpp>

struct DlgLine { std::string who, text; };
struct DlgScene { std::vector<DlgLine> lines; std::vector<std::pair<std::string, int>> set; bool sub = false, still = false; };//still = nobody moves until its over

struct Story {
    std::map<std::string, DlgScene> scenes;
    std::map<std::string, int> flags;
    const DlgScene* cur = nullptr;
    std::string curName;
    std::string done;//name of the scene that just finished, reset it once it is handled
    size_t idx = 0;
    float shown = 0.0f;
    float cps = 45.0f;
    float hold = 0.0f;
    float need = 0.0f;//the recorded line is this long, the subtitle waits for it
    bool active = false, staging = false;//staging = he is walking to his spot
};

inline bool loadStory(Story& s, const std::string& path) {
    std::ifstream in(path);
    if (!in) return false;
    nlohmann::json j = nlohmann::json::parse(in, nullptr, false);
    if (j.is_discarded() || !j.contains("scenes")) { printf("dialogue json is broken\n"); return false; }
    for (auto& [name, sc] : j["scenes"].items()) {
        DlgScene d;
        for (auto& l : sc.value("lines", nlohmann::json::array()))
            d.lines.push_back({ l.value("who", ""), l.value("text", "") });
        if (sc.contains("set"))
            for (auto& [k, v] : sc["set"].items()) d.set.push_back({ k, v.get<int>() });
        d.sub = sc.value("sub", true);
        d.still = sc.value("still", false);
        s.scenes[name] = d;
    }
    return true;
}

inline int flagOf(const Story& s, const std::string& k) {
    auto it = s.flags.find(k);
    return it == s.flags.end() ? 0 : it->second;
}

inline void startScene(Story& s, const std::string& name) {
    auto it = s.scenes.find(name);
    if (it == s.scenes.end() || it->second.lines.empty()) { printf("no scene called %s\n", name.c_str()); return; }
    s.cur = &it->second; s.curName = name; s.idx = 0; s.shown = 0; s.hold = 0; s.active = true; s.done.clear();
}

inline bool storyBlocks(const Story& s) {
    return s.staging || (s.active && (!s.cur->sub || s.cur->still));
}

inline void storyAdvance(Story& s);

//subtitle scenes show the whole line, wait a bit and move on by themselves
inline void storyUpdate(Story& s, float dt) {
    if (!s.active) return;
    if (!s.cur->sub) { s.shown += s.cps * dt; return; }
    const std::string& t = s.cur->lines[s.idx].text;
    s.shown = (float)t.size();
    s.hold += dt;
    if (s.hold >= (s.need > 0 ? s.need : 1.2f + 0.045f * (float)t.size())) storyAdvance(s);
}

inline void storyAdvance(Story& s) {
    if (!s.active) return;
    const std::string& t = s.cur->lines[s.idx].text;
    if (s.shown < (float)t.size()) { s.shown = (float)t.size(); return; }
    s.idx++;
    s.shown = 0;
    s.hold = 0;
    if (s.idx >= s.cur->lines.size()) {
        for (auto& kv : s.cur->set) s.flags[kv.first] = kv.second;
        s.done = s.curName;
        s.active = false;
    }
}

inline std::vector<std::string> wrapText(const std::string& t, size_t maxChars) {
    std::vector<std::string> out;
    std::string line, word;
    auto flushWord = [&]() {
        if (word.empty()) return;
        if (!line.empty() && line.size() + 1 + word.size() > maxChars) { out.push_back(line); line.clear(); }
        if (!line.empty()) line += ' ';
        line += word;
        word.clear();
    };
    for (char c : t) {
        if (c == ' ') flushWord();
        else if (c == '\n') { flushWord(); out.push_back(line); line.clear(); }
        else word += c;
    }
    flushWord();
    if (!line.empty()) out.push_back(line);
    return out;
}

//the rows to draw right now, same wrapping as the full text, only the first n chars show
inline std::vector<std::string> revealRows(const std::string& text, size_t shown, size_t maxChars) {
    std::vector<std::string> rows = wrapText(text, maxChars), out;
    size_t left = shown;
    for (const std::string& r : rows) {
        if (left == 0) break;
        out.push_back(r.substr(0, std::min(left, r.size())));
        left = left > r.size() + 1 ? left - (r.size() + 1) : 0;
    }
    return out;
}
