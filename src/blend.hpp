#pragma once
#include <vector>
#include <string>
#include <cmath>
#include "character.hpp"

//crossfade between clips, blends the local joint poses (not matrices) so rotations stay clean
struct PoseBlend {
    std::vector<Trs> last, from;//last = what was drawn last frame, from = pose we are fading out of
    const Clip* clip = nullptr;
    float lastT = 0, fadeT = 0, fadeLen = 0.0f;
    bool fading = false;
};

inline float fadeFor(const Clip* c) {
    if (!c) return 0.3f;
    std::string n = c->name;
    for (char& ch : n) ch = (char)std::tolower((unsigned char)ch);
    for (const char* k : { "hit", "stagger", "react", "push", "shoved" }) if (n.find(k) != std::string::npos) return 0.08f;//hits have to snap
    if (n == "fire") return 0.02f;
    for (const char* k : { "talk", "dismiss", "headshake", "pickup" }) if (n.find(k) != std::string::npos) return 0.4f;
    if (n == "aim" || n == "reload") return 0.16f;
    for (const char* k : { "stab", "slash", "hit", "attack", "bite", "shoot" })
        if (n.find(k) != std::string::npos) return 0.12f;//snappy going into an action
    if (n.find("death") != std::string::npos || n.find("dying") != std::string::npos) return 0.2f;
    return 0.3f;//settling back into idle or walk is slow
}

inline void evaluateBlended(const Skeleton& sk, PoseBlend& pb, const Clip* clip, float t, float dt,
                            std::vector<simd::float4x4>& palette) {
    size_t n = sk.parent.size();
    std::vector<Trs> local = sk.restPose;
    float tt = t;
    if (clip && clip->duration > 0) { tt = std::fmod(t, clip->duration); if (tt < 0) tt += clip->duration; }
    if (clip) for (const Channel& c : clip->channels) sampleChannel(c, tt, local[c.joint]);

    bool restarted = clip && clip == pb.clip && t + 0.05f < pb.lastT;//same clip started over, would pop
    if ((clip != pb.clip || restarted) && pb.last.size() == n) {
        pb.from = pb.last;
        pb.fadeT = 0; pb.fadeLen = fadeFor(clip); pb.fading = true;
    }
    pb.clip = clip; pb.lastT = t;

    if (pb.fading) {
        pb.fadeT += dt;
        float u = std::min(1.0f, pb.fadeT / std::max(pb.fadeLen, 1e-4f));
        float w = u * u * (3.0f - 2.0f * u);//smoothstep
        for (size_t j = 0; j < n && j < pb.from.size(); j++) {
            Trs& a = pb.from[j];
            Trs& b = local[j];
            Trs o = b;
            for (int i = 0; i < 3; i++) { o.t[i] = a.t[i] + (b.t[i] - a.t[i]) * w; o.s[i] = a.s[i] + (b.s[i] - a.s[i]) * w; }
            slerp4(a.r, b.r, w, o.r);
            local[j] = o;
        }
        if (u >= 1.0f) pb.fading = false;
    }
    pb.last = local;

    std::vector<simd::float4x4> global(n);
    palette.resize(n);
    for (size_t j = 0; j < n; j++) {
        simd::float4x4 L = trsToMatrix(local[j]);
        global[j] = (sk.parent[j] < 0) ? sk.rootBase[j] * L : global[sk.parent[j]] * L;
        palette[j] = global[j] * sk.inverseBind[j];
    }
}
