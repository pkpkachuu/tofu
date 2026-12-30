#pragma once
#include <Metal/Metal.hpp>
#include <string>
#include <cstdio>
#include <fstream>
#include "stb_image.h"
#include "dialogue.hpp"

constexpr float kUiW = 640.0f, kUiH = 360.0f;

struct TextRenderer {
    MTL::RenderPipelineState* pso = nullptr;
    MTL::DepthStencilState* dss = nullptr;
    MTL::Texture* atlas = nullptr;
    int cw = 8, ch = 19, cols = 16, aw = 128, ah = 114;
    bool ok = false;
    MTL::RenderPipelineState* pso2 = nullptr;
    MTL::Texture* atlas2 = nullptr;
    float w2[96] = {};
    int cw2 = 30, ch2 = 42, aw2 = 480, ah2 = 252;
    float pad2 = 3.0f;
    bool ok2 = false;
};

struct GlyphC { float x, y, w, h, u, v, uw, vh, r, g, b, a; };

inline MTL::Texture* makeAlphaTexture(MTL::Device* dev, const std::string& path, int& w, int& h) {
    int n = 0;
    stbi_uc* px = stbi_load(path.c_str(), &w, &h, &n, 1);
    if (!px) return nullptr;
    MTL::TextureDescriptor* td = MTL::TextureDescriptor::texture2DDescriptor(MTL::PixelFormatR8Unorm, w, h, false);
    td->setUsage(MTL::TextureUsageShaderRead);
    MTL::Texture* tex = dev->newTexture(td);
    tex->replaceRegion(MTL::Region::Make2D(0, 0, w, h), 0, px, (size_t)w);
    stbi_image_free(px);
    return tex;
}

inline MTL::RenderPipelineState* makeTextPSO(MTL::Device* dev, MTL::Library* lib, MTL::PixelFormat fmt, int msaa, const char* fsName) {
    MTL::Function* vs = lib->newFunction(NS::String::string("text_vs", NS::UTF8StringEncoding));
    MTL::Function* fs = lib->newFunction(NS::String::string(fsName, NS::UTF8StringEncoding));
    if (!vs || !fs) { printf("text shader not found: %s\n", fsName); return nullptr; }
    MTL::RenderPipelineDescriptor* d = MTL::RenderPipelineDescriptor::alloc()->init();
    d->setVertexFunction(vs);
    d->setFragmentFunction(fs);
    MTL::RenderPipelineColorAttachmentDescriptor* ca = d->colorAttachments()->object(0);
    ca->setPixelFormat(fmt);
    ca->setBlendingEnabled(true);
    ca->setSourceRGBBlendFactor(MTL::BlendFactorSourceAlpha);
    ca->setDestinationRGBBlendFactor(MTL::BlendFactorOneMinusSourceAlpha);
    ca->setSourceAlphaBlendFactor(MTL::BlendFactorOne);
    ca->setDestinationAlphaBlendFactor(MTL::BlendFactorOneMinusSourceAlpha);
    d->setDepthAttachmentPixelFormat(MTL::PixelFormatDepth32Float);
    d->setRasterSampleCount(msaa);
    NS::Error* e = nullptr;
    MTL::RenderPipelineState* p = dev->newRenderPipelineState(d, &e);
    if (!p) printf("text pipeline error: %s\n", e->localizedDescription()->utf8String());
    d->release(); vs->release(); fs->release();
    return p;
}

inline bool initText(TextRenderer& t, MTL::Device* dev, MTL::Library* lib, MTL::PixelFormat fmt, int msaa, const std::string& path) {
    int w = 0, h = 0;
    t.atlas = makeAlphaTexture(dev, path, w, h);
    if (!t.atlas) return false;
    t.aw = w; t.ah = h; t.cw = w / t.cols; t.ch = h / 6;
    t.pso = makeTextPSO(dev, lib, fmt, msaa, "text_fs");

    MTL::DepthStencilDescriptor* dd = MTL::DepthStencilDescriptor::alloc()->init();
    dd->setDepthCompareFunction(MTL::CompareFunctionAlways);
    dd->setDepthWriteEnabled(false);
    t.dss = dev->newDepthStencilState(dd);
    dd->release();
    t.ok = t.pso != nullptr;

    std::string dir = path.substr(0, path.find_last_of('/'));
    int w2 = 0, h2 = 0;
    t.atlas2 = makeAlphaTexture(dev, dir + "/font2.png", w2, h2);
    std::ifstream in(dir + "/font2.w");
    bool widths = (bool)in;
    for (int i = 0; i < 96 && widths; i++) widths = (bool)(in >> t.w2[i]);
    if (t.atlas2 && widths) {
        t.aw2 = w2; t.ah2 = h2; t.cw2 = w2 / 16; t.ch2 = h2 / 6;
        t.pso2 = makeTextPSO(dev, lib, fmt, msaa, "text2_fs");
        t.ok2 = t.pso2 != nullptr;
    }
    return t.ok;
}

inline void releaseText(TextRenderer& t) {
    if (t.pso) t.pso->release();
    if (t.dss) t.dss->release();
    if (t.atlas) t.atlas->release();
    if (t.pso2) t.pso2->release();
    if (t.atlas2) t.atlas2->release();
}

inline void textBegin(MTL::RenderCommandEncoder* enc, const TextRenderer& t) {
    enc->setRenderPipelineState(t.pso);
    enc->setDepthStencilState(t.dss);
    enc->setFragmentTexture(t.atlas, 0);
}

inline void drawCell(MTL::RenderCommandEncoder* enc, const TextRenderer& t, float x, float y, float w, float h, int idx, float r, float g, float b, float a) {
    GlyphC c = { x, y, w, h,
                 (float)((idx % t.cols) * t.cw) / t.aw, (float)((idx / t.cols) * t.ch) / t.ah,
                 (float)t.cw / t.aw, (float)t.ch / t.ah, r, g, b, a };
    enc->setVertexBytes(&c, sizeof(c), 0);
    enc->setFragmentBytes(&c, sizeof(c), 0);
    enc->drawPrimitives(MTL::PrimitiveTypeTriangleStrip, NS::UInteger(0), NS::UInteger(4));
}

inline void drawRect(MTL::RenderCommandEncoder* enc, const TextRenderer& t, float x, float y, float w, float h, float r, float g, float b, float a) {
    drawCell(enc, t, x, y, w, h, 95, r, g, b, a);
}

inline void drawText(MTL::RenderCommandEncoder* enc, const TextRenderer& t, float x, float y, const std::string& s, float r, float g, float b, float a) {
    for (size_t i = 0; i < s.size(); i++) {
        int c = (unsigned char)s[i];
        if (c <= 32 || c >= 127) continue;
        drawCell(enc, t, x + (float)i * t.cw, y, (float)t.cw, (float)t.ch, c - 32, r, g, b, a);
    }
}

inline void drawTextCentered(MTL::RenderCommandEncoder* enc, const TextRenderer& t, float y, const std::string& s, float r, float g, float b, float a) {
    drawText(enc, t, (kUiW - (float)s.size() * t.cw) * 0.5f, y, s, r, g, b, a);
}

inline void drawCell2(MTL::RenderCommandEncoder* enc, const TextRenderer& t, float x, float y, float w, float h, int idx, float r, float g, float b, float a) {
    GlyphC c = { x, y, w, h,
                 (float)((idx % 16) * t.cw2) / t.aw2, (float)((idx / 16) * t.ch2) / t.ah2,
                 (float)t.cw2 / t.aw2, (float)t.ch2 / t.ah2, r, g, b, a };
    enc->setVertexBytes(&c, sizeof(c), 0);
    enc->setFragmentBytes(&c, sizeof(c), 0);
    enc->drawPrimitives(MTL::PrimitiveTypeTriangleStrip, NS::UInteger(0), NS::UInteger(4));
}

constexpr float kTrack2 = 3.0f;

inline float textWidth2(const TextRenderer& t, const std::string& s, float scale) {
    float w = 0;
    for (char c : s) { int i = (unsigned char)c - 32; if (i >= 0 && i < 95) w += (t.w2[i] + kTrack2) * scale; }
    return w;
}

inline std::vector<std::string> wrapText2(const TextRenderer& t, const std::string& text, float maxPx, float scale) {
    std::vector<std::string> out;
    std::string line, word;
    auto flush = [&]() {
        if (word.empty()) return;
        std::string tryLine = line.empty() ? word : line + " " + word;
        if (!line.empty() && textWidth2(t, tryLine, scale) > maxPx) { out.push_back(line); line = word; }
        else line = tryLine;
        word.clear();
    };
    for (char c : text) { if (c == ' ') flush(); else word += c; }
    flush();
    if (!line.empty()) out.push_back(line);
    return out;
}

inline void drawText2(MTL::RenderCommandEncoder* enc, const TextRenderer& t, float x, float y, const std::string& s, float r, float g, float b, float a, float scale) {
    enc->setRenderPipelineState(t.pso2);
    enc->setFragmentTexture(t.atlas2, 0);
    float cx = x;
    for (char ch : s) {
        int i = (unsigned char)ch - 32;
        if (i < 0 || i >= 95) continue;
        if (i > 0)
            drawCell2(enc, t, cx - t.pad2 * scale, y, (float)t.cw2 * scale, (float)t.ch2 * scale, i, r, g, b, a);
        cx += (t.w2[i] + kTrack2) * scale;
    }
    textBegin(enc, t);
}

inline void drawLabel(MTL::RenderCommandEncoder* enc, const TextRenderer& t, float x, float y, const std::string& s, bool center, float r, float g, float b) {
    if (!t.ok2) { drawText(enc, t, x, y, s, r, g, b, 1.0f); return; }
    const float sc = 0.42f;
    if (center) x = (kUiW - textWidth2(t, s, sc)) * 0.5f;
    drawText2(enc, t, x + 1, y + 1, s, 0.0f, 0.0f, 0.0f, 0.8f, sc);
    drawText2(enc, t, x, y, s, r, g, b, 1.0f, sc);
}

inline void drawStory(MTL::RenderCommandEncoder* enc, const TextRenderer& t, const Story& s, float time) {
    if (!s.active) return;
    const DlgLine& ln = s.cur->lines[s.idx];
    if (s.cur->sub) {
        if (t.ok2) {
            const float sc = 0.42f, lh = 15.0f;
            std::vector<std::string> rows = wrapText2(t, ln.text, 500.0f, sc);
            float y = 338.0f - (float)rows.size() * lh;
            for (size_t i = 0; i < rows.size(); i++) {
                float x = (kUiW - textWidth2(t, rows[i], sc)) * 0.5f, yy = y + (float)i * lh;
                drawText2(enc, t, x + 1, yy + 1, rows[i], 0.0f, 0.0f, 0.0f, 0.8f, sc);
                drawText2(enc, t, x, yy, rows[i], 0.86f, 0.86f, 0.8f, 1.0f, sc);
            }
            return;
        }
        std::vector<std::string> rows = wrapText(ln.text, 64);
        float y = 330.0f - (float)rows.size() * (t.ch + 1);
        for (size_t i = 0; i < rows.size(); i++) {
            float x = (kUiW - (float)rows[i].size() * t.cw) * 0.5f, yy = y + (float)i * (t.ch + 1);
            drawText(enc, t, x + 1, yy + 1, rows[i], 0.0f, 0.0f, 0.0f, 0.85f);
            drawText(enc, t, x, yy, rows[i], 0.85f, 0.85f, 0.8f, 1.0f);
        }
        return;
    }
    float bx = 16, by = 258, bw = kUiW - 32, bh = 92;
    drawRect(enc, t, bx - 2, by - 2, bw + 4, bh + 4, 0.55f, 0.6f, 0.62f, 0.9f);
    drawRect(enc, t, bx, by, bw, bh, 0.02f, 0.03f, 0.04f, 0.92f);
    if (!ln.who.empty()) drawText(enc, t, bx + 10, by + 4, ln.who, 1.0f, 0.82f, 0.35f, 1.0f);
    std::vector<std::string> rows = revealRows(ln.text, (size_t)s.shown, (size_t)((bw - 20) / t.cw));
    for (size_t i = 0; i < rows.size() && i < 3; i++)
        drawText(enc, t, bx + 10, by + 4 + (float)(i + 1) * (t.ch + 1), rows[i], 0.92f, 0.93f, 0.9f, 1.0f);
    if (s.shown >= (float)ln.text.size() && ((int)(time * 2.0f) & 1))
        drawText(enc, t, bx + bw - 34, by + bh - 22, "[F]", 0.9f, 0.9f, 0.9f, 1.0f);
}
