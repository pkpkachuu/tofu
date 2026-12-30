#pragma once
#include <string>
#include <vector>
#include <cstdlib>
#include <cstring>
#include "character.hpp"
#include "char_gpu.hpp"
#include "blend.hpp"
#include "core/math.hpp"

struct Actor { CharacterAsset asset; CharacterGPU gpu; bool ok = false; };

struct Npc {
    std::string name, room;
    Actor* actor = nullptr;
    float x = 0, y = 0, zOff = 0, yaw = 0, scale = 1.0f;
    const Clip* clip = nullptr;
    float t = 0;
    bool on = true, randomClips = false, freeze = false;
    MTL::Buffer* pal[3] = {};
    PoseBlend blend;
    float dt = 0.016f;
};

inline bool loadActor(Actor& a, MTL::Device* dev, MTL::Library* lib, MTL::PixelFormat fmt, int msaa, const std::string& path) {
    try { a.asset = loadCharacter(path); }
    catch (const std::exception& ex) { printf("%s: %s\n", path.c_str(), ex.what()); return false; }
    a.ok = createCharacterGPU(a.gpu, dev, lib, a.asset, fmt, msaa);
    if (a.ok) {
        printf("actor %s: %zu joints\n", path.c_str(), a.asset.skeleton.parent.size());
        for (const Clip& c : a.asset.clips) printf("  clip \"%s\" %.2f s\n", c.name.c_str(), c.duration);
    }
    return a.ok;
}

inline Npc makeNpc(MTL::Device* dev, Actor* a, const char* name, const char* room, float x, float y, float zOff, float yaw, float scale, bool randomClips) {
    Npc n;
    n.name = name; n.room = room; n.actor = a;
    n.x = x; n.y = y; n.zOff = zOff; n.yaw = yaw; n.scale = scale; n.randomClips = randomClips;
    size_t bytes = a->asset.skeleton.parent.size() * sizeof(simd::float4x4);
    for (int i = 0; i < 3; i++) n.pal[i] = dev->newBuffer(bytes, MTL::ResourceStorageModeShared);
    if (!a->asset.clips.empty()) n.clip = &a->asset.clips[0];
    return n;
}

inline void npcPlay(Npc& n, const char* part) {
    const Clip* c = findClip(n.actor->asset, part);
    if (c && c != n.clip) { n.clip = c; n.t = 0; }
}

//random clips only run while talking, a started one is always finished, then he rests on the first frame
inline void npcUpdate(Npc& n, float dt, bool talking) {
    n.dt = dt;
    const std::vector<Clip>& cl = n.actor->asset.clips;
    if (cl.empty() || !n.clip) return;
    if (n.freeze) return;
    if (!n.randomClips) {
        n.t += dt;
        if (n.clip->name == "Death") n.t = std::min(n.t, n.clip->duration - 0.002f);//stays down, even while the fight is paused
        return;
    }
    if (!talking) n.t = 0.0f;//hands go back down when its not his line
    else {
        n.t += dt;
        if (n.t >= n.clip->duration) {
            n.clip = &cl[(size_t)std::rand() % cl.size()]; n.t = 0.0001f;
        }
    }
}

inline void npcDraw(MTL::RenderCommandEncoder* enc, Npc& n, const simd::float4x4& viewProj, float floorZ,
                    float charScale, float light, int slot, MTL::CullMode cull) {
    static std::vector<simd::float4x4> pal;
    evaluateBlended(n.actor->asset.skeleton, n.blend, n.clip, n.t, n.dt, pal);
    std::memcpy(n.pal[slot]->contents(), pal.data(), pal.size() * sizeof(simd::float4x4));
    CharacterGPU g = n.actor->gpu;
    for (int i = 0; i < 3; i++) g.palette[i] = n.pal[i];
    simd::float4x4 sc = matrix_identity_float4x4;
    sc.columns[0].x = sc.columns[1].y = sc.columns[2].z = charScale * n.scale;
    CharFrame cf;
    cf.viewProj = viewProj;
    cf.model = translate(simd::float3{ n.x, n.y, floorZ + n.zOff }) * rotateZ(n.yaw) * sc * gltfToWorld();
    cf.lightDir = simd::float4{ -0.3f, -0.4f, -0.85f, light };
    drawCharacter(enc, g, n.actor->asset, cf, slot, cull);
}

inline void npcRelease(Npc& n) {
    for (auto* b : n.pal) if (b) b->release();
}
