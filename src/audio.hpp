#pragma once
#include <SDL.h>
#include <string>
#include <vector>
#include <map>
#include <cmath>
#include <cstdio>
#include <algorithm>
#include <filesystem>

//small mixer on top of sdl. everything in assets/sound is loaded by file name, name_1 name_2 name_3 are picked at random
struct Clip16 { std::vector<float> s; };//mono 44100

struct Playing {
    const Clip16* c = nullptr;
    size_t pos = 0;
    float vol = 1, pan = 0;
    bool ui = false;//keeps going in the menus and has no echo
};

struct Loop { const Clip16* c = nullptr; size_t pos = 0; float vol = 0, want = 0; bool ui = false; };

struct Audio {
    SDL_AudioDeviceID dev = 0;
    std::map<std::string, std::vector<Clip16>> clips;
    std::vector<Playing> on;
    std::map<std::string, Loop> loops;
    Clip16 line;//the voice line that is playing right now
    size_t linePos = 0;
    bool frozen = false;//game sounds stop in the menus
    bool voices = false;
    float wet = 0.15f, duck = 1;
    std::vector<float> comb[4], ap[2];
    size_t cp[4] = {}, app[2] = {};
    float low[4] = {};

    static bool loadWav(const std::string& path, Clip16& out) {
        SDL_AudioSpec spec; Uint8* buf = nullptr; Uint32 len = 0;
        if (!SDL_LoadWAV(path.c_str(), &spec, &buf, &len)) { printf("sound %s: %s\n", path.c_str(), SDL_GetError()); return false; }
        SDL_AudioCVT cvt;
        if (SDL_BuildAudioCVT(&cvt, spec.format, spec.channels, spec.freq, AUDIO_F32SYS, 1, 44100) < 0) { SDL_FreeWAV(buf); return false; }
        cvt.len = (int)len;
        std::vector<Uint8> tmp((size_t)len * std::max(1, cvt.len_mult));
        std::copy(buf, buf + len, tmp.begin());
        cvt.buf = tmp.data();
        SDL_FreeWAV(buf);
        int bytes = (int)len;
        if (cvt.needed) { SDL_ConvertAudio(&cvt); bytes = cvt.len_cvt; }
        const float* f = (const float*)tmp.data();
        out.s.assign(f, f + bytes / 4);
        return true;
    }

    void echoSetup() {
        const int c[4] = { 1557, 1617, 1491, 1422 }, a[2] = { 225, 556 };
        for (int i = 0; i < 4; i++) comb[i].assign(c[i] * 2, 0.0f);
        for (int i = 0; i < 2; i++) ap[i].assign(a[i], 0.0f);
    }

    float echo(float x) {
        float y = 0;
        for (int i = 0; i < 4; i++) {
            float& d = comb[i][cp[i]];
            low[i] = d * 0.65f + low[i] * 0.35f;
            y += d;
            d = x + low[i] * 0.72f;
            cp[i] = (cp[i] + 1) % comb[i].size();
        }
        for (int i = 0; i < 2; i++) {
            float& d = ap[i][app[i]];
            float o = d - y * 0.5f;
            d = y + o * 0.5f; y = o;
            app[i] = (app[i] + 1) % ap[i].size();
        }
        return y * 0.25f;
    }

    void mix(float* out, int frames) {
        for (int i = 0; i < frames; i++) {
            float l = 0, r = 0, game = 0;
            const bool talking = !frozen && linePos < line.s.size();
            duck += ((talking ? 0.45f : 1.0f) - duck) * 0.0004f;//everything steps back a bit under a voice
            for (auto& kv : loops) {
                Loop& p = kv.second;
                p.vol += ((frozen && !p.ui ? 0.0f : p.want) - p.vol) * 0.00008f;
                if (!p.c || p.c->s.empty() || p.vol < 0.0005f) continue;
                float s = p.c->s[p.pos] * p.vol * (p.ui ? 1.0f : duck);
                p.pos = (p.pos + 1) % p.c->s.size();
                l += s; r += s;
            }
            for (Playing& p : on) {
                if (frozen && !p.ui) continue;
                if (p.pos >= p.c->s.size()) continue;
                float s = p.c->s[p.pos++] * p.vol * (p.ui ? 1.0f : duck);
                l += s * std::min(1.0f, 1.0f - p.pan); r += s * std::min(1.0f, 1.0f + p.pan);
                if (!p.ui) game += s;
            }
            if (talking) { float s = line.s[linePos++]; l += s; r += s; game += s * 0.6f; }
            float e = frozen ? 0.0f : echo(game) * wet;
            l += e; r += e;
            out[i * 2] = std::tanh(l * 0.9f); out[i * 2 + 1] = std::tanh(r * 0.9f);
        }
        on.erase(std::remove_if(on.begin(), on.end(), [](const Playing& p) { return p.pos >= p.c->s.size(); }), on.end());
    }

    void load(const std::string& dir) {
        echoSetup();
        if (!std::filesystem::exists(dir)) { printf("no assets/sound, game is silent\n"); return; }
        std::vector<std::string> names;
        for (auto& f : std::filesystem::directory_iterator(dir)) if (f.path().extension() == ".wav") names.push_back(f.path().stem().string());
        std::sort(names.begin(), names.end());
        for (const std::string& n : names) {
            Clip16 c;
            if (!loadWav(dir + "/" + n + ".wav", c)) continue;
            std::string key = n;
            size_t u = n.find_last_of('_');
            if (u != std::string::npos && u + 1 < n.size() && n.find_first_not_of("0123456789", u + 1) == std::string::npos) key = n.substr(0, u);
            clips[key].push_back(std::move(c));
        }
        printf("sounds: %zu\n", names.size());
    }

    void open() {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) { printf("no audio: %s\n", SDL_GetError()); return; }
        SDL_AudioSpec want{}, have{};
        want.freq = 44100; want.format = AUDIO_F32SYS; want.channels = 2; want.samples = 512; want.userdata = this;
        want.callback = [](void* u, Uint8* s, int len) { ((Audio*)u)->mix((float*)s, len / 8); };
        dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
        if (!dev) { printf("no audio: %s\n", SDL_GetError()); return; }
        SDL_PauseAudioDevice(dev, 0);
    }
    void close() { if (dev) SDL_CloseAudioDevice(dev); dev = 0; }
    void lock() { if (dev) SDL_LockAudioDevice(dev); }
    void unlock() { if (dev) SDL_UnlockAudioDevice(dev); }

    void play(const char* name, float vol = 1, float pan = 0, bool ui = false) {
        auto it = clips.find(name);
        if (it == clips.end() || vol < 0.01f) return;
        lock();
        if (on.size() < 40) on.push_back({ &it->second[(size_t)std::rand() % it->second.size()], 0, vol, std::clamp(pan, -0.8f, 0.8f), ui });
        unlock();
    }
    void loop(const char* name, float vol, bool ui = false) {
        auto it = clips.find(name);
        if (it == clips.end()) return;
        lock();
        Loop& p = loops[name];
        if (p.want < 0.001f && p.vol < 0.001f) p.pos = 0;
        p.c = &it->second[0]; p.want = vol; p.ui = ui;
        unlock();
    }
    //returns how long it is, 0 if nobody recorded it yet
    float say(const std::string& path) {
        Clip16 c;
        if (voices && !path.empty() && std::filesystem::exists(path)) loadWav(path, c);
        lock(); line = std::move(c); linePos = 0; unlock();
        return (float)line.s.size() / 44100.0f;
    }
    void stopGame() {
        lock();
        on.erase(std::remove_if(on.begin(), on.end(), [](const Playing& p) { return !p.ui; }), on.end());
        line.s.clear(); linePos = 0;
        unlock();
    }
};
