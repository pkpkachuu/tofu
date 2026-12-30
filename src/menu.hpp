#pragma once
#include <string>
#include <vector>
#include <cmath>
#include <fstream>
#include <SDL.h>
#include "text.hpp"
#include "audio.hpp"

enum class Screen { Title, Controls, Play, Pause, PauseControls, End, Credits };
enum class MenuDo { Nothing, Start, Resume, Room, Over, Quit, ToTitle };

//text only unless somebody turns them on, the choice is kept in application support
inline std::string voicesFile() {
    char* d = SDL_GetPrefPath("Tofu", "Camisado");
    const std::string p = d ? std::string(d) + "voices.txt" : "";
    SDL_free(d);
    return p;
}
inline bool voicesSaved() { std::ifstream in(voicesFile()); int v = 0; in >> v; return v == 1; }

struct Menu {
    Screen at = Screen::Title;
    int sel = 0, ending = 0;
    float t = 0;//seconds on this screen
    bool lit = true;
    float roll = 0;//how far the credits went
    bool voices = voicesSaved();
};

inline std::vector<const char*> menuItems(Screen s, bool voices) {
    const char* v = voices ? "Voices: On" : "Voices: Off";
    if (s == Screen::Title) return { "Play", v, "Exit" };
    if (s == Screen::Pause) return { "Resume", "Restart room", "Start over", "Controls", v, "Exit" };
    return {};
}
inline void menuGo(Menu& m, Screen s) { m.at = s; m.sel = 0; m.t = 0; }
inline bool menuCover(const Menu& m) { return m.at != Screen::Play && m.at != Screen::Pause; }//hides the game completely

inline MenuDo menuKey(Menu& m, SDL_Keycode k, Audio& a) {
    const bool ok = k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_f || k == SDLK_SPACE, esc = k == SDLK_ESCAPE;
    if (m.at == Screen::Controls) { a.play("ui_pick", 1, 0, true); if (esc) menuGo(m, Screen::Title); else { menuGo(m, Screen::Play); return MenuDo::Start; } return MenuDo::Nothing; }
    if (m.at == Screen::PauseControls) { a.play("ui_pick", 1, 0, true); menuGo(m, Screen::Pause); m.sel = 3; return MenuDo::Nothing; }
    if (m.at == Screen::Credits) { if (esc) { a.play("ui_pick", 1, 0, true); menuGo(m, Screen::Title); } return MenuDo::Nothing; }
    if (m.at == Screen::End) { if (m.t > 3.0f && (ok || esc)) { a.play("ui_pick", 1, 0, true); menuGo(m, Screen::Credits); m.roll = 0; return MenuDo::ToTitle; } return MenuDo::Nothing; }
    const int n = (int)menuItems(m.at, m.voices).size();
    if (n == 0) return MenuDo::Nothing;
    if (k == SDLK_UP || k == SDLK_w) { m.sel = (m.sel + n - 1) % n; a.play("ui_move", 1, 0, true); }
    if (k == SDLK_DOWN || k == SDLK_s) { m.sel = (m.sel + 1) % n; a.play("ui_move", 1, 0, true); }
    if (esc && m.at == Screen::Pause) { menuGo(m, Screen::Play); return MenuDo::Resume; }
    if (m.sel == (m.at == Screen::Title ? 1 : 4) && (ok || k == SDLK_LEFT || k == SDLK_RIGHT || k == SDLK_a || k == SDLK_d)) {
        m.voices = !m.voices; a.play("ui_pick", 1, 0, true);
        std::ofstream(voicesFile()) << (m.voices ? 1 : 0);
        return MenuDo::Nothing;
    }
    if (!ok) return MenuDo::Nothing;
    a.play("ui_pick", 1, 0, true);
    if (m.at == Screen::Title) { if (m.sel == 2) return MenuDo::Quit; menuGo(m, Screen::Controls); return MenuDo::Nothing; }
    const MenuDo pick[6] = { MenuDo::Resume, MenuDo::Room, MenuDo::Over, MenuDo::Nothing, MenuDo::Nothing, MenuDo::Quit };
    const MenuDo d = pick[m.sel];
    if (d == MenuDo::Nothing) menuGo(m, Screen::PauseControls);
    else if (d != MenuDo::Quit) menuGo(m, Screen::Play);
    return d;
}

//assets/ui/credits.txt: #heading, *big name, role|name|licence, >last line
struct CreditLine { char kind; std::string a, b, c; float y; };
inline std::vector<CreditLine>& creditLines() { static std::vector<CreditLine> l; return l; }
constexpr float kRollV = 27.0f, kRollStop = 172.0f;
inline void creditsLoad(const std::string& path) {
    std::ifstream in(path);
    std::string s; float y = 0;
    creditLines().clear();
    while (std::getline(in, s)) {
        if (!s.empty() && s.back() == '\r') s.pop_back();
        if (s.empty()) { y += 16; continue; }
        CreditLine c{ 't', s, "", "", y };
        const size_t bar = s.find('|');
        if (s[0] == '#') { c.kind = 'h'; c.a = s.substr(1); c.y = y + 14; y += 42; }
        else if (s[0] == '*') { c.kind = 'n'; c.a = s.substr(1); y += 24; }
        else if (s[0] == '>') { c.kind = 'e'; c.a = s.substr(1); c.y = y + 200; }
        else { if (bar != std::string::npos) { c.kind = 'r'; c.a = s.substr(0, bar); c.b = s.substr(bar + 1); const size_t lic = c.b.find('|'); if (lic != std::string::npos) { c.c = c.b.substr(lic + 1); c.b.resize(lic); } } y += 17; }
        creditLines().push_back(c);
    }
}
inline float rollEnd() { return creditLines().empty() ? 0 : creditLines().back().y + 360.0f - kRollStop; }

//broken neon: mostly on, now and then it stutters
inline void menuTick(Menu& m, Audio& a, float dt) {
    m.t += dt;
    const float c = std::fmod(m.t, 7.3f);
    const bool lit = m.t < 0.5f ? std::fmod(m.t, 0.17f) > 0.1f : !((c > 5.0f && c < 5.07f) || (c > 5.16f && c < 5.3f) || (c > 5.38f && c < 5.42f));
    if (m.at == Screen::Title && lit != m.lit) a.play("neon", 1, 0, true);
    m.lit = lit;
    a.frozen = m.at != Screen::Play;
    if (a.voices != m.voices) { a.voices = m.voices; if (!a.voices) a.say(""); }
    const bool credits = m.at == Screen::Credits;
    if (credits) {
        const Uint8* k = SDL_GetKeyboardState(nullptr);
        const bool fast = m.t > 0.6f && (k[SDL_SCANCODE_RETURN] || k[SDL_SCANCODE_SPACE] || k[SDL_SCANCODE_DOWN] || k[SDL_SCANCODE_S]);
        m.roll += kRollV * (fast ? 6.0f : 1.0f) * dt;
        if (m.roll > rollEnd() + kRollV * 6.0f) menuGo(m, Screen::Title);//the last line stays for 6 seconds
    }
    if (!a.clips.count("loop_credits") && a.clips.count("loop_party")) a.clips["loop_credits"] = a.clips["loop_party"];
    a.loop("loop_credits", credits && m.roll < rollEnd() + kRollV * 3.0f ? 0.7f : 0, true);
    a.loop("loop_title", menuCover(m) && !credits ? 0.6f : 0, true);
}

struct MenuGfx {
    MTL::Texture *on = nullptr, *off = nullptr, *back = nullptr, *end = nullptr, *font = nullptr;
    float w[96] = {};
    int fw = 128, fh = 60;
};

inline MTL::Texture* menuTex(MTL::Device* dev, const std::string& path) {
    int w = 0, h = 0, n = 0;
    stbi_uc* px = stbi_load(path.c_str(), &w, &h, &n, 4);
    if (!px) { printf("menu picture missing: %s\n", path.c_str()); return nullptr; }
    MTL::TextureDescriptor* d = MTL::TextureDescriptor::texture2DDescriptor(MTL::PixelFormatRGBA8Unorm, w, h, false);
    d->setUsage(MTL::TextureUsageShaderRead);
    MTL::Texture* t = dev->newTexture(d);
    t->replaceRegion(MTL::Region::Make2D(0, 0, w, h), 0, px, (size_t)w * 4);
    stbi_image_free(px);
    return t;
}
inline void menuLoad(MenuGfx& g, MTL::Device* dev, const std::string& dir) {
    g.on = menuTex(dev, dir + "/title_on.jpg"); g.off = menuTex(dev, dir + "/title_off.jpg");
    g.back = menuTex(dev, dir + "/menu.jpg"); g.end = menuTex(dev, dir + "/end.jpg");
    g.font = makeAlphaTexture(dev, dir + "/font3.png", g.fw, g.fh);
    creditsLoad(dir + "/credits.txt");
    std::ifstream in(dir + "/font3.w");
    for (float& w : g.w) in >> w;
}
inline void menuRelease(MenuGfx& g) { for (MTL::Texture* t : { g.on, g.off, g.back, g.end, g.font }) if (t) t->release(); }

inline MTL::Texture* menuPicture(const MenuGfx& g, const Menu& m) {
    if (m.at == Screen::Title) return m.lit ? g.on : g.off;
    return m.at == Screen::End ? g.end : g.back;
}

inline float pixWidth(const MenuGfx& g, const std::string& s, float sc) {
    float w = 0;
    for (char c : s) if (c >= 32 && c < 127) w += g.w[c - 32] * sc;
    return w - sc;
}
//x is the left edge, or the middle, or the right edge
inline void pixText(MTL::RenderCommandEncoder* enc, const TextRenderer& t, const MenuGfx& g, float x, float y, const std::string& s, float sc, int align, float r, float gr, float b, float a = 1) {
    if (!g.font) return;
    textBegin(enc, t);
    enc->setFragmentTexture(g.font, 0);
    if (align == 1) x -= pixWidth(g, s, sc) * 0.5f;
    if (align == 2) x -= pixWidth(g, s, sc);
    const float cw = (float)g.fw / 16, ch = (float)g.fh / 6;
    for (int pass = 0; pass < 2; pass++) {
        float cx = x + (pass ? 0 : sc), cy = y + (pass ? 0 : sc);
        for (char c : s) {
            if (c < 32 || c > 126) continue;
            const int i = c - 32;
            GlyphC q = { cx, cy, cw * sc, ch * sc, (float)(i % 16) / 16, (float)(i / 16) / 6, 1.0f / 16, 1.0f / 6,
                         pass ? r : 0.01f, pass ? gr : 0.01f, pass ? b : 0.02f, pass ? a : a * 0.85f };
            enc->setVertexBytes(&q, sizeof(q), 0);
            enc->setFragmentBytes(&q, sizeof(q), 0);
            enc->drawPrimitives(MTL::PrimitiveTypeTriangleStrip, NS::UInteger(0), NS::UInteger(4));
            cx += g.w[i] * sc;
        }
    }
    textBegin(enc, t);
}

//same spots as drawLabel but in the menu font
inline void pixLabel(MTL::RenderCommandEncoder* enc, const TextRenderer& t, const MenuGfx& g, float x, float y, const std::string& s, bool center, float r, float gr, float b) {
    if (!g.font) { drawLabel(enc, t, x, y, s, center, r, gr, b); return; }
    const float sc = 1.33f, left = center ? kUiW * 0.5f : x;
    for (int i = 0; i < 4; i++) pixText(enc, t, g, left + (i == 0 ? -sc : i == 1 ? sc : 0), y + (i == 2 ? -sc : i == 3 ? sc : 0), s, sc, center ? 1 : 0, 0.01f, 0.01f, 0.02f, 0.85f);//outline, the lamps are bright
    pixText(enc, t, g, left, y, s, sc, center ? 1 : 0, r, gr, b);
}

inline void menuDraw(MTL::RenderCommandEncoder* enc, const TextRenderer& t, const MenuGfx& g, const Menu& m) {
    if (m.at == Screen::Play || !t.ok) return;
    const float cr = 0.91f, cg = 0.89f, cb = 0.84f;
    textBegin(enc, t);
    if (m.at == Screen::Pause) {
        drawRect(enc, t, -2, -2, kUiW + 4, kUiH + 4, 0.01f, 0.01f, 0.015f, 0.72f);
        pixText(enc, t, g, kUiW * 0.5f, 62, "PAUSED", 3, 1, 0.78f, 0.13f, 0.23f);
    }
    const auto items = menuItems(m.at, m.voices);
    const float y0 = m.at == Screen::Title ? 258.0f : 124.0f, step = m.at == Screen::Title ? 30.0f : 34.0f, sc = m.at == Screen::Title ? 2.33f : 2.0f;
    for (size_t i = 0; i < items.size(); i++) {
        const bool on = (int)i == m.sel; const float y = y0 + step * (float)i;
        pixText(enc, t, g, kUiW * 0.5f, y, items[i], sc, 1, on ? cr : 0.48f, on ? cg : 0.46f, on ? cb : 0.44f);
        if (on) pixText(enc, t, g, kUiW * 0.5f - pixWidth(g, items[i], sc) * 0.5f - 12, y, ">", sc, 2, 0.78f, 0.13f, 0.23f);
    }
    if (m.at == Screen::Controls || m.at == Screen::PauseControls) {
        static const char* const keys[10][2] = { {"WASD / Arrows", "walk and turn"}, {"A  D", "switch target when aiming"}, {"R", "run on / off"}, {"F", "open, take, use"}, {"G", "knife / pistol"},
            {"Enter", "slash, shoot, reload"}, {"Space", "hold to aim"}, {"X", "push"}, {"Q", "use herb"}, {"Esc", "pause"} };
        pixText(enc, t, g, kUiW * 0.5f, 18, "CONTROLS", 2.67f, 1, 0.78f, 0.13f, 0.23f);
        for (int i = 0; i < 10; i++) {
            const float y = 63.0f + 24.0f * (float)i;
            pixText(enc, t, g, 268, y, keys[i][0], 1.67f, 2, cr, cg, cb);
            pixText(enc, t, g, 293, y, keys[i][1], 1.67f, 0, 0.72f, 0.7f, 0.67f);
        }
        if (std::fmod(m.t, 1.2f) < 0.8f) pixText(enc, t, g, kUiW * 0.5f, 325, "Press any key", 1.33f, 1, 0.55f, 0.53f, 0.5f);
    }
    if (m.at == Screen::Credits) {
        drawRect(enc, t, -2, -2, kUiW + 4, kUiH + 4, 0, 0, 0, 1);
        const float up = std::min(m.roll, rollEnd());
        for (const CreditLine& c : creditLines()) {
            const float y = 360.0f + c.y - up;
            if (y < -30 || y > 365) continue;
            const float a = std::clamp(std::min(y - 4, 340.0f - y) / 40.0f, 0.0f, 1.0f);
            if (c.kind == 'h') pixText(enc, t, g, kUiW * 0.5f, y, c.a, 2, 1, 0.78f, 0.13f, 0.23f, a);
            else if (c.kind == 'n') pixText(enc, t, g, kUiW * 0.5f, y, c.a, 1.67f, 1, cr, cg, cb, a);
            else if (c.kind == 'r') {
                pixText(enc, t, g, 308, y, c.a, 1.33f, 2, 0.55f, 0.53f, 0.5f, a);
                pixText(enc, t, g, 332, y, c.b, 1.33f, 0, cr, cg, cb, a);
                if (!c.c.empty()) pixText(enc, t, g, 332 + pixWidth(g, c.b, 1.33f) + 10, y + 2, c.c, 1, 0, 0.78f, 0.3f, 0.36f, a);
            } else pixText(enc, t, g, kUiW * 0.5f, y, c.a, 1.33f, 1, cr, cg, cb, a);
        }
    }
    if (m.at == Screen::End) {
        auto in = [&](float from) { return std::clamp((m.t - from) / 1.2f, 0.0f, 1.0f); };
        pixText(enc, t, g, kUiW * 0.5f, 306, m.ending == 2 ? "Nobody left behind." : "You left him behind.", 1.33f, 1, 0.62f, 0.6f, 0.57f, in(2.6f));
        if (m.t > 5.0f && std::fmod(m.t, 1.4f) < 0.95f) pixText(enc, t, g, kUiW * 0.5f, 334, "Press Enter", 1.33f, 1, 0.5f, 0.48f, 0.46f);
        const float black = 1.0f - std::clamp(m.t / 2.5f, 0.0f, 1.0f);//comes up out of the open door
        if (black > 0) drawRect(enc, t, -2, -2, kUiW + 4, kUiH + 4, 0, 0, 0, black);
    } else if (m.at == Screen::Title && m.t < 1.0f) drawRect(enc, t, -2, -2, kUiW + 4, kUiH + 4, 0, 0, 0, 1.0f - m.t);
}
