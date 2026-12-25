#pragma once
#include <Metal/Metal.hpp>
#include <vector>
#include <cstdio>
#include "character.hpp"

struct CharFrame { simd::float4x4 viewProj; simd::float4x4 model; simd::float4 lightDir; };

struct CharacterGPU {
    MTL::Buffer* vbuf = nullptr;
    MTL::Buffer* ibuf = nullptr;
    MTL::Buffer* palette[3] = {};//one per frame in flight, cpu writes slot N while gpu reads the other two
    std::vector<MTL::Texture*> textures;
    MTL::RenderPipelineState* pso = nullptr;
};

//glb is y up, front is +z. our world is z up, so (x,y,z) -> (x,-z,y). front ends up as -y
inline simd::float4x4 gltfToWorld() {
    simd::float4x4 m = matrix_identity_float4x4;
    m.columns[0] = simd::float4{ 1, 0, 0, 0 };
    m.columns[1] = simd::float4{ 0, 0, 1, 0 };
    m.columns[2] = simd::float4{ 0, -1, 0, 0 };
    return m;
}

inline bool createCharacterGPU(CharacterGPU& g, MTL::Device* dev, MTL::Library* lib, const CharacterAsset& a,
                               MTL::PixelFormat colorFmt, int sampleCount) {
    MTL::Function* vsf = lib->newFunction(NS::String::string("char_vs", NS::UTF8StringEncoding));
    MTL::Function* fsf = lib->newFunction(NS::String::string("char_fs", NS::UTF8StringEncoding));
    if (!vsf || !fsf) { printf("char shaders not found in metallib\n"); return false; }

    MTL::VertexDescriptor* vd = MTL::VertexDescriptor::alloc()->init();
    auto attr = [&](int i, MTL::VertexFormat f, int off) {
        MTL::VertexAttributeDescriptor* at = vd->attributes()->object(i);
        at->setFormat(f); at->setOffset(off); at->setBufferIndex(0);
    };
    attr(0, MTL::VertexFormatFloat3, 0);//pos
    attr(1, MTL::VertexFormatFloat3, 12);//normal
    attr(2, MTL::VertexFormatFloat2, 24);//uv
    attr(3, MTL::VertexFormatUChar4, 32);//joints, shader reads uint4
    attr(4, MTL::VertexFormatFloat4, 36);//weights
    vd->layouts()->object(0)->setStride(sizeof(SkinnedVertex));
    vd->layouts()->object(0)->setStepFunction(MTL::VertexStepFunctionPerVertex);

    MTL::RenderPipelineDescriptor* d = MTL::RenderPipelineDescriptor::alloc()->init();
    d->setVertexFunction(vsf);
    d->setFragmentFunction(fsf);
    d->setVertexDescriptor(vd);
    d->colorAttachments()->object(0)->setPixelFormat(colorFmt);
    d->setDepthAttachmentPixelFormat(MTL::PixelFormatDepth32Float);
    d->setRasterSampleCount(sampleCount);
    NS::Error* e = nullptr;
    g.pso = dev->newRenderPipelineState(d, &e);
    if (!g.pso) printf("char pipeline error: %s\n", e->localizedDescription()->utf8String());
    d->release(); vd->release(); vsf->release(); fsf->release();
    if (!g.pso) return false;

    g.vbuf = dev->newBuffer(a.vertices.data(), a.vertices.size() * sizeof(SkinnedVertex), MTL::ResourceStorageModeShared);
    g.ibuf = dev->newBuffer(a.indices.data(), a.indices.size() * sizeof(uint32_t), MTL::ResourceStorageModeShared);
    size_t palBytes = a.skeleton.parent.size() * sizeof(simd::float4x4);
    for (int i = 0; i < 3; i++) g.palette[i] = dev->newBuffer(palBytes, MTL::ResourceStorageModeShared);

    for (const ImageData& im : a.textures) {
        MTL::TextureDescriptor* td = MTL::TextureDescriptor::texture2DDescriptor(MTL::PixelFormatRGBA8Unorm, im.w, im.h, false);
        td->setUsage(MTL::TextureUsageShaderRead);
        MTL::Texture* t = dev->newTexture(td);
        t->replaceRegion(MTL::Region::Make2D(0, 0, im.w, im.h), 0, im.rgba.data(), (size_t)im.w * 4);
        g.textures.push_back(t);
    }
    return true;
}

//write this frames palette into its slot (slot = frame number % 3)
inline void uploadPalette(CharacterGPU& g, int slot, const std::vector<simd::float4x4>& pal) {
    std::memcpy(g.palette[slot]->contents(), pal.data(), pal.size() * sizeof(simd::float4x4));
}

//caller sets the depth state first (greater + write), and the viewport
inline void drawCharacter(MTL::RenderCommandEncoder* enc, const CharacterGPU& g, const CharacterAsset& a,
                          const CharFrame& f, int slot, MTL::CullMode cull) {
    enc->setRenderPipelineState(g.pso);
    enc->setFrontFacingWinding(MTL::WindingCounterClockwise);//gltf triangles are ccw, metal default is clockwise
    enc->setCullMode(cull);
    enc->setVertexBuffer(g.vbuf, 0, 0);
    enc->setVertexBytes(&f, sizeof(f), 1);
    enc->setVertexBuffer(g.palette[slot], 0, 2);
    enc->setFragmentBytes(&f, sizeof(f), 1);
    for (const SubMesh& sm : a.subMeshes) {
        enc->setFragmentTexture(g.textures[sm.texture], 0);
        enc->drawIndexedPrimitives(MTL::PrimitiveTypeTriangle, NS::UInteger(sm.indexCount), MTL::IndexTypeUInt32,
                                   g.ibuf, NS::UInteger(sm.indexStart) * sizeof(uint32_t));
    }
    enc->setCullMode(MTL::CullModeNone);//put it back so the cubes dont care
    enc->setFrontFacingWinding(MTL::WindingClockwise);
}

inline void releaseCharacterGPU(CharacterGPU& g) {
    if (g.vbuf) g.vbuf->release();
    if (g.ibuf) g.ibuf->release();
    for (auto* p : g.palette) if (p) p->release();
    for (auto* t : g.textures) t->release();
    if (g.pso) g.pso->release();
}
