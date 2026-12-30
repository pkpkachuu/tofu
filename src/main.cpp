#include <SDL.h>
#include <stdexcept>
#include <string>
#include <SDL_metal.h>
#include <Foundation/Foundation.hpp>
#include <Metal/Metal.hpp>
#include <QuartzCore/QuartzCore.hpp>
#include <cstdio>
#include <cmath>
#include <string>
#include <dispatch/dispatch.h>
#include <vector>
#include <cstdint>
#include <algorithm>
#include <filesystem>
#include "core/math.hpp"
#include "room.hpp"
#include "paths.hpp"
#include "stb_image.h"
#include "character.hpp"
#include "char_gpu.hpp"
#include "game.hpp"
#include "room101.hpp"
#include "walkgrid.hpp"
#include "dialogue.hpp"
#include "npc.hpp"
#include "combat.hpp"
#include "gun.hpp"
#include "ambush.hpp"
#include "beats.hpp"
#include "stage.hpp"
#include "talk.hpp"
#include "bag.hpp"
#include "layers.hpp"
#include "packed.hpp"
#include "boss.hpp"
#include "bayview.hpp"
#include "text.hpp"
#include "menu.hpp"
#include "sfx.hpp"

constexpr int SCREEN_WIDTH = 1920;
constexpr int SCREEN_HEIGHT = 1080;
constexpr int kMSAA = 1;

//helpers
static MTL::RenderPipelineState* makePSO(MTL::Device* dev, MTL::Library* lib,
                                         const char* vsName, const char* fsName, MTL::PixelFormat colorFmt) {
    MTL::Function* vsf = lib->newFunction(NS::String::string(vsName, NS::UTF8StringEncoding));
    MTL::Function* fsf = lib->newFunction(NS::String::string(fsName, NS::UTF8StringEncoding));
    if (!vsf || !fsf) { printf("shader function not found: %s / %s\n", vsName, fsName); return nullptr; }
    MTL::RenderPipelineDescriptor* d = MTL::RenderPipelineDescriptor::alloc()->init();
    d->setVertexFunction(vsf);
    d->setFragmentFunction(fsf);
    d->colorAttachments()->object(0)->setPixelFormat(colorFmt);
    d->setDepthAttachmentPixelFormat(MTL::PixelFormatDepth32Float);
    d->setRasterSampleCount(kMSAA);
    NS::Error* e = nullptr;
    MTL::RenderPipelineState* p = dev->newRenderPipelineState(d, &e);
    if (!p) printf("pipeline error: %s\n", e->localizedDescription()->utf8String());
    d->release(); vsf->release(); fsf->release();
    return p;
}
//read only texture filled from cpu memory
static MTL::Texture* makeUploadTexture(MTL::Device* dev, MTL::PixelFormat fmt, int w, int h,
                                       const void* data, size_t bytesPerRow) {
    MTL::TextureDescriptor* d = MTL::TextureDescriptor::texture2DDescriptor(fmt, w, h, false);
    d->setUsage(MTL::TextureUsageShaderRead);
    MTL::Texture* t = dev->newTexture(d);
    t->replaceRegion(MTL::Region::Make2D(0, 0, w, h), 0, data, bytesPerRow);
    return t;
}
struct CubeVertex { float pos[3]; float col[3]; };//24 bytes, same as in shader

int main(int argc, char* argv[]){
    //runtime error thingie
    if(SDL_Init(SDL_INIT_VIDEO) < 0){
        throw std::runtime_error(std::string("SDL_Init failed!! why?: ")+SDL_GetError());
    }
    //creating window using sdl2
    //basically a pointer that points to a variable of sdl_window type thingie
    SDL_Window* window = SDL_CreateWindow("Camisado", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, SCREEN_WIDTH, SCREEN_HEIGHT, SDL_WINDOW_METAL| SDL_WINDOW_ALLOW_HIGHDPI| SDL_WINDOW_RESIZABLE);
    if(window == nullptr){
        throw std::runtime_error(std::string("SDL_CreateWindow failed: ") + SDL_GetError());
    }
    SDL_MetalView view = SDL_Metal_CreateView(window);
    //CA core animation, basically Apple's graphics rendering and animation framework, also known as Quartz Core
    CA::MetalLayer* metalLayer = static_cast<CA::MetalLayer*>(SDL_Metal_GetLayer(view));
    MTL::Device* device = MTL::CreateSystemDefaultDevice();//get the gpu
    metalLayer->setDevice(device);//handing it to thw layer, without this the layer has no GPU to give drawables for.
    printf("GPU: %s\n", device->name()->utf8String());
    MTL::CommandQueue* queue = device->newCommandQueue();
    char* base = SDL_GetBasePath();
    std::string libPath = std::string(base) + std::string("shaders.metallib");
    SDL_free(base);
    NS::Error* err = nullptr;

    MTL::Library* library = device->newLibrary(   NS::String::string(libPath.c_str(),NS::UTF8StringEncoding ), &err);
    if(!library){
        printf("%s",err->localizedDescription()->utf8String() );
        return -1;
    }
    dispatch_semaphore_t frameSem = dispatch_semaphore_create(3);

    metalLayer->setPixelFormat(MTL::PixelFormatBGRA8Unorm);
    int pw = 0, ph = 0;
    SDL_Metal_GetDrawableSize(window, &pw, &ph);
    metalLayer->setDrawableSize(CGSizeMake(pw,ph));
    //create the depth texture
    MTL::TextureDescriptor* td = MTL::TextureDescriptor::texture2DDescriptor(MTL::PixelFormatDepth32Float, pw,ph, false);
    td->setUsage(MTL::TextureUsageRenderTarget); //how texture is gonna be used,attached to a render pass
    td->setStorageMode(MTL::StorageModePrivate);//storage pvt to gpu only, cpu cant do shit
    MTL::Texture* depthTex = device->newTexture(td);//takes td and allocates gpu memory on device
    printf("pw = %d ph = %d \n", pw, ph);

    //load room
    const std::string dir = resDir("exports", TOFU_EXPORTS_DIR);//path from cmake
    ///lambda
   
    RoomCamera cam;
    std::vector<float> depth;
    MTL::Texture* colorTex = nullptr;
    MTL::Texture* depthImgTex = nullptr;
    RoomLayers layers;
    std::string depthTag;//which crates are gone in the depth we have now
    auto crateTag = [&]() { return std::string(layers.on.count("crates_A_smashed") ? "A" : "") + (layers.on.count("crates_B_smashed") ? "B" : ""); };
    auto crateDepth = [&](const std::string& name) {//broken crates need their own depth, or he walks behind one thats not there
        depthTag = crateTag();
        std::vector<float> d;
        if (name.rfind("FIREBAY", 0) == 0 && !depthTag.empty() && loadPackedDepth(dir + "/" + name + "_depth_s" + depthTag + ".png", cam.width, cam.height, d)) return d;
        return loadDepth(dir + "/" + cam.depthFile, cam.width, cam.height);
    };
    auto loadRoom = [&](const std::string& name) -> bool {
        //free the old room first, both are nullptr the first time
        if (colorTex) { colorTex->release(); colorTex = nullptr; }
        if (depthImgTex) { depthImgTex->release(); depthImgTex = nullptr; }
        try {
            cam = parseCamera(dir + "/" + name + "_camera.json");
        } catch (const std::exception& ex) {
            printf("camera load failed: %s\n", ex.what());
            return false;
        }
        printf("camera: %d x %d, fovY = %.2f deg, near %.2f far %.1f, position (%.2f, %.2f, %.2f)\n",
               cam.width, cam.height, cam.fovYRad * 180.0f / 3.14159265f, cam.nearZ, cam.farZ,
               cam.cameraToWorld.columns[3].x, cam.cameraToWorld.columns[3].y, cam.cameraToWorld.columns[3].z);

        int iw = 0, ih = 0, ich = 0;
        stbi_uc* pixels = stbi_load((dir + "/" + cam.colorFile).c_str(), &iw, &ih, &ich, 4);//force rgba
        if (!pixels) { printf("png load failed: %s\n", stbi_failure_reason()); return false; }
        if (iw != cam.width || ih != cam.height) {
            printf("png size %d x %d does not match camera json %d x %d\n", iw, ih, cam.width, cam.height);
            stbi_image_free(pixels);//dont leak it on the error path
            return false;
        }
        try {
            depth = crateDepth(name);//checks file size too
        } catch (const std::exception& ex) {
            printf("depth load failed: %s\n", ex.what());
            stbi_image_free(pixels);
            return false;
        }
        //plain RGBA8Unorm so no srgb thingie, png bytes just pass thru
        layers.load(dir, name, pixels, iw, ih);
        if (layers.active()) {
            const std::vector<uint8_t>& px = layers.stack();
            colorTex = makeUploadTexture(device, MTL::PixelFormatRGBA8Unorm, iw, ih, px.data(), (size_t)iw * 4);
        } else
        colorTex = makeUploadTexture(device, MTL::PixelFormatRGBA8Unorm, iw, ih, pixels, (size_t)iw * 4);
        stbi_image_free(pixels);
        depthImgTex = makeUploadTexture(device, MTL::PixelFormatR32Float, cam.width, cam.height,
                                        depth.data(), (size_t)cam.width * sizeof(float));
        return true;
    };//lambda end
    if (!loadRoom("101-A")) return -1;
    {
        const int tp[3][2] = { {960, 540}, {300, 700}, {1500, 900} };
        for (auto& p : tp) {
            float dep = depth[(size_t)p[1] * cam.width + p[0]];
            simd::float3 w = unprojectPixel(cam, (float)p[0], (float)p[1], dep);
            simd::float2 q = projectToPixel(cam, w);
            float e = std::hypot(q.x - p[0], q.y - p[1]);
            printf("%s round trip px(%d,%d) depth %.3f m -> world (%.2f, %.2f, %.2f), error %.5f px\n",
                   e < 0.01f ? "PASS" : "FAIL", p[0], p[1], dep, w.x, w.y, w.z, e);
        }
    }

    MTL::Function* vs = library->newFunction(
    NS::String::string("vs_main", NS::UTF8StringEncoding));
    MTL::Function* fs = library->newFunction(
    NS::String::string("fs_main", NS::UTF8StringEncoding));

    MTL::RenderPipelineDescriptor* pd = MTL::RenderPipelineDescriptor::alloc()->init();
    MTL::DepthStencilDescriptor* dd = MTL::DepthStencilDescriptor::alloc()->init();
    dd->setDepthCompareFunction(MTL::CompareFunctionGreater);
    dd->setDepthWriteEnabled(true);
    MTL::DepthStencilState* dss = device->newDepthStencilState(dd);
    dd->release();
    pd->setVertexFunction(vs);
    pd->setFragmentFunction( fs );
    pd->colorAttachments()->object(0)->setPixelFormat(metalLayer->pixelFormat());
    pd->setDepthAttachmentPixelFormat(MTL::PixelFormatDepth32Float);//tell pipeline about depth
    pd->setRasterSampleCount(kMSAA);
    MTL::RenderPipelineState* pso = device->newRenderPipelineState(pd, &err);
    if(!pso){
        printf("%s",err->localizedDescription()->utf8String() );
        return -1;
    }

    //bg + cube setup
    MTL::PixelFormat layerFmt = metalLayer->pixelFormat();
    MTL::RenderPipelineState* bgPSO      = makePSO(device, library, "bg_vs",   "bg_prefill_fs", layerFmt);
    MTL::RenderPipelineState* bgDepthPSO = makePSO(device, library, "bg_vs",   "bg_depth_fs", layerFmt);
    MTL::RenderPipelineState* cubePSO    = makePSO(device, library, "cube_vs", "cube_fs",     layerFmt);
    if (!bgPSO || !bgDepthPSO || !cubePSO) return -1;
    TextRenderer txt;
    Story story;
    if (!initText(txt, device, library, layerFmt, kMSAA, std::string(resDir("assets", TOFU_ASSETS_DIR)) + "/font.png")) printf("no font, text is off\n");
    if (!loadStory(story, std::string(resDir("assets", TOFU_ASSETS_DIR)) + "/dialogue.json")) printf("no dialogue.json\n");

    //depth view ignores depth, always passes and never writes
    MTL::DepthStencilDescriptor* ddBg = MTL::DepthStencilDescriptor::alloc()->init();
    ddBg->setDepthCompareFunction(MTL::CompareFunctionAlways);
    ddBg->setDepthWriteEnabled(false);
    MTL::DepthStencilState* dssBg = device->newDepthStencilState(ddBg);
    ddBg->release();
    //prefill always passes but WRITES the rooms depth into the depth buffer
    MTL::DepthStencilDescriptor* ddPre = MTL::DepthStencilDescriptor::alloc()->init();
    ddPre->setDepthCompareFunction(MTL::CompareFunctionAlways);
    ddPre->setDepthWriteEnabled(true);
    MTL::DepthStencilState* dssPrefill = device->newDepthStencilState(ddPre);
    ddPre->release();

    CubeVertex cubeVerts[8] = {
        {{-.5f,-.5f,-.5f},{1,0,0}}, {{ .5f,-.5f,-.5f},{0,1,0}},
        {{ .5f, .5f,-.5f},{0,0,1}}, {{-.5f, .5f,-.5f},{1,1,0}},
        {{-.5f,-.5f, .5f},{1,0,1}}, {{ .5f,-.5f, .5f},{0,1,1}},
        {{ .5f, .5f, .5f},{1,1,1}}, {{-.5f, .5f, .5f},{.3f,.3f,.3f}} };
    uint16_t cubeIdx[36] = { 0,2,1, 0,3,2,  4,5,6, 4,6,7,  0,4,7, 0,7,3,
                             1,2,6, 1,6,5,  0,1,5, 0,5,4,  3,7,6, 3,6,2 };
    MTL::Buffer* vbuf = device->newBuffer(cubeVerts, sizeof(cubeVerts), MTL::ResourceStorageModeShared);
    MTL::Buffer* ibuf = device->newBuffer(cubeIdx, sizeof(cubeIdx), MTL::ResourceStorageModeShared);

    //2 test cubes on the floor, if math is right they sit flat
    int markerPx[2][2] = { {700, 900}, {1150, 900} };
    simd::float4x4 markerM[2];
    auto placeMarkers = [&]() {
        for (int i = 0; i < 2; i++) {
            float dep = depth[(size_t)markerPx[i][1] * cam.width + markerPx[i][0]];
            simd::float3 w = unprojectPixel(cam, (float)markerPx[i][0], (float)markerPx[i][1], dep);
            w.z += 0.15f;
            markerM[i] = translate(w) * scale(simd::float3{0.3f, 0.3f, 0.3f});
        }
    };
    placeMarkers();
    //boxes as x0,y0,x1,y1, first draft, just for looking at them
    const float boxes[5][4] = {
        {2.65f, -1.50f, 4.50f, -0.60f},//bookshelf
        {-0.70f, -1.45f, 0.80f, -0.20f},//side table
        {-1.55f, 3.00f, 0.10f, 4.00f},//wheelchair
        {-1.75f, 0.45f, 1.35f, 2.25f},//bed
        {-1.80f, -1.55f, 4.40f, 4.00f} };//room edges
    std::vector<simd::float4x4> boxCubes;
    for (int b = 0; b < 5; b++)
        for (int cx = 0; cx < 2; cx++) for (int cy = 0; cy < 2; cy++) {
            simd::float3 p = { boxes[b][cx ? 2 : 0], boxes[b][cy ? 3 : 1], -0.86f + 0.3f };
            boxCubes.push_back(translate(p) * scale(simd::float3{0.15f, 0.15f, 0.15f}));
        }
    //room cam uses image aspect not window aspect
    float imgAspect = (float)cam.width / (float)cam.height;
    simd::float4x4 P = perspectiveRevZ(cam.fovYRad, imgAspect, cam.nearZ, cam.farZ);
    simd::float4x4 V = cam.view;
    auto updateCamera = [&]() {
    imgAspect = (float)cam.width / (float)cam.height;
    P = perspectiveRevZ(cam.fovYRad, imgAspect, cam.nearZ, cam.farZ);
    V = cam.view;
};

    //msaa targets, only used when kMSAA > 1
    MTL::Texture* msaaColorTex = nullptr;
    auto makeMsaaTargets = [&]() {
        if (kMSAA <= 1) return;
        if (msaaColorTex) msaaColorTex->release();
        MTL::TextureDescriptor* c = MTL::TextureDescriptor::texture2DDescriptor(layerFmt, pw, ph, false);
        c->setTextureType(MTL::TextureType2DMultisample);
        c->setSampleCount(kMSAA);
        c->setUsage(MTL::TextureUsageRenderTarget);
        c->setStorageMode(MTL::StorageModePrivate);
        msaaColorTex = device->newTexture(c);
        depthTex->release();//the depth needs the same sample count
        MTL::TextureDescriptor* dd2 = MTL::TextureDescriptor::texture2DDescriptor(MTL::PixelFormatDepth32Float, pw, ph, false);
        dd2->setTextureType(MTL::TextureType2DMultisample);
        dd2->setSampleCount(kMSAA);
        dd2->setUsage(MTL::TextureUsageRenderTarget);
        dd2->setStorageMode(MTL::StorageModePrivate);
        depthTex = device->newTexture(dd2);
    };
    makeMsaaTargets();

    CharacterAsset ch;
    CharacterGPU chGpu;
    bool haveChar = false;
    {
        const std::string assetDir = resDir("assets", TOFU_ASSETS_DIR);
        const char* tryNames[2] = { "character.glb", "test_skin.glb" };
        for (const char* nm : tryNames) {
            try {
                ch = loadCharacter(assetDir + "/" + nm);
                haveChar = true;
                printf("character: %s, %zu verts, %zu joints, %zu submeshes, height %.2f m, weight violations %d, joint violations %d\n",
                       nm, ch.vertices.size(), ch.skeleton.parent.size(), ch.subMeshes.size(), ch.maxY - ch.minY,
                       ch.weightViolations, ch.jointViolations);
                for (const Clip& c : ch.clips) printf("  clip \"%s\" %.2f s\n", c.name.c_str(), c.duration);
                break;
            } catch (const std::exception& ex) {
                printf("%s: %s\n", nm, ex.what());
            }
        }
        if (haveChar) haveChar = createCharacterGPU(chGpu, device, library, ch, layerFmt, kMSAA);
    }
    //skeleton sanity, rest pose should be identity (or the mesh node matrix)
    std::vector<simd::float4x4> palette;
    if (haveChar) {
        evaluatePose(ch.skeleton, nullptr, 0, palette);
        float worst = 0;
        for (auto& J : palette) for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++)
            worst = std::max(worst, std::fabs(J.columns[c][r] - palette[0].columns[c][r]));
        printf("%s bind pose test, worst error %.2e\n", worst < 1e-3f ? "PASS" : "FAIL", worst);
    }
    Actor adminActor, policeActor, yakuActor, bossActor;
    Actor copActor, zombieActor, knifeGfx, gunGfx, flashGfx, cardGfx;
    Gun gun;
    Ambush amb;
    Boss boss;
    bool ended = false;
    BayView bayView; std::string viewRoom;//zoom in the fire bay
    constexpr bool kDebug = false;//true brings the test keys back
    bool debugKeys = false;//key `
    Beats beats;
    Stage stage;
    Talk talk;
    Menu menu;
    MenuGfx menuGfx;
    menuLoad(menuGfx, device, std::string(resDir("assets", TOFU_ASSETS_DIR)) + "/ui");
    Audio audio;
    Sfx sfx;
    audio.load(std::string(resDir("assets", TOFU_ASSETS_DIR)) + "/sound");
    audio.open();
    Gun gunAt;//bullets he walked in with
    Bag bag, bagAt;//bagAt = what he had when he walked in, a retry goes back to that
    float bagT = 0; std::string bagMsg;
    float entryX = 2.2f, entryY = 3.3f;//where he walked into this room, dying puts him back there
    int held = 0;//0 knife, 1 pistol
    std::vector<Npc> npcs;
    {
        const std::string ad = resDir("assets", TOFU_ASSETS_DIR);
        loadActor(copActor, device, library, layerFmt, kMSAA, ad + "/cop.glb");
        loadActor(zombieActor, device, library, layerFmt, kMSAA, ad + "/zombie.glb");
        loadActor(adminActor, device, library, layerFmt, kMSAA, ad + "/zombie_admin.glb");
        loadActor(policeActor, device, library, layerFmt, kMSAA, ad + "/zombie_cop.glb");
        loadActor(yakuActor, device, library, layerFmt, kMSAA, ad + "/zombie_yaku.glb");
        loadActor(bossActor, device, library, layerFmt, kMSAA, ad + "/boss.glb");
        if (bossActor.ok) { npcs.push_back(makeNpc(device, &bossActor, "boss", "firebay", 6.8f, 5.6f, 0.0f, -1.2f, 1.2f, false)); npcPlay(npcs.back(), "listen"); }
        loadActor(knifeGfx, device, library, layerFmt, kMSAA, ad + "/knife.glb");
        loadActor(gunGfx, device, library, layerFmt, kMSAA, ad + "/pistol.glb");
        loadActor(flashGfx, device, library, layerFmt, kMSAA, ad + "/flash.glb");
        loadActor(cardGfx, device, library, layerFmt, kMSAA, ad + "/card.glb");
        if (copActor.ok) npcs.push_back(makeNpc(device, &copActor, "cop", "101", 1.51f, 2.49f, -0.07f, 1.571f, 0.93f, true));
        if (zombieActor.ok) { npcs.push_back(makeNpc(device, &zombieActor, "zombie", "hall", 2.0f, 6.0f, 0.0f, 0.0f, 0.9f, false)); npcPlay(npcs.back(), "idle"); }
    }
    bool npcEdit = false;
    PoseBlend heroBlend;
    size_t npcSel = 0;
    Fighter hero;
    std::vector<Foe> foes;
    for (size_t i = 0; i < npcs.size(); i++) if (npcs[i].name == "zombie") foes.push_back(makeFoe(npcs[i], i));
    bool wantAttack = false;
    const Clip* idleClip = haveChar ? findClip(ch, "idle") : nullptr;
    const Clip* walkClip = haveChar ? findClip(ch, "walk") : nullptr;
    if (haveChar && !idleClip && !ch.clips.empty()) idleClip = &ch.clips[0];
    if (!walkClip) walkClip = idleClip;
    const Clip* runClip = haveChar ? findClip(ch, "run") : nullptr;
    const Clip* weakWalk = haveChar ? findClip(ch, "injuredwalk") : nullptr;
    const Clip* weakIdle = haveChar ? findClip(ch, "injuredidle") : nullptr;
    const Clip* aimClip = haveChar ? findClip(ch, "aim") : nullptr;
    const float weakHp = 40.0f;//at or under this he limps and cant run

    //camera forward/right flattened onto the floor, so I/J/K/L move relative to the screen
    auto flat = [](simd::float4 v) {
        float l = std::sqrt(v.x * v.x + v.y * v.y);
        return simd::float2{ v.x / l, v.y / l };
    };
    
    simd::float2 camFwd = flat(simd::float4{ -cam.cameraToWorld.columns[2].x, -cam.cameraToWorld.columns[2].y, 0, 0 });
    simd::float2 camRight = flat(cam.cameraToWorld.columns[0]);
    //start on the floor between the cubes
    simd::float3 charPos;
    {
        int sx = 930, sy = 900;
        charPos = unprojectPixel(cam, (float)sx, (float)sy, depth[(size_t)sy * cam.width + sx]);
    }
    float charYaw = std::atan2(-camFwd.x, camFwd.y);//facing the camera
    Player player{2.2f, 3.3f, charYaw - 1.5707963f};//free spot by the bed foot
    auto mapWorld = [&](const char* file, float x0, float y0) {
        World w;
        w.map = loadMap(std::string(resDir("maps", TOFU_MAPS_DIR)) + "/" + file, x0, y0);
        return w;
    };
    World world = mapWorld("101.png", -1.0f, -1.0f);
    std::string curRoom = "101-A";
    struct HallCam { const char* name; RoomCamera cam; };
    std::vector<HallCam> hallCams;
    for (const char* n : { "102_A", "102_B", "102_C" })
        if (std::filesystem::exists(dir + "/" + n + "_camera.json")) hallCams.push_back({ n, parseCamera(dir + "/" + n + "_camera.json") });
    std::vector<HallCam> bayCams;
    for (const char* n : { "FIREBAY-A", "FIREBAY-B" })
        if (std::filesystem::exists(dir + "/" + n + "_camera.json")) bayCams.push_back({ n, parseCamera(dir + "/" + n + "_camera.json") });
    auto camScore = [](const RoomCamera& c, float x, float y, float fz, float hgt, float& pxH) {
        float f = (c.height * 0.5f) / std::tan(c.fovYRad * 0.5f);
        float best = 1e9f, py0 = 0, py1 = 0;
        for (int k = 0; k < 2; k++) {
            float z = k ? fz + hgt : fz;
            auto row = [&](int r) { return c.view.columns[0][r] * x + c.view.columns[1][r] * y + c.view.columns[2][r] * z + c.view.columns[3][r]; };
            float d = -row(2);
            if (d <= 0.3f) return -1e9f;
            float px = f * row(0) / d + c.width * 0.5f, py = -f * row(1) / d + c.height * 0.5f;
            best = std::min(best, std::min(std::min(px, c.width - px), std::min(py, c.height - py + (k ? 0.0f : 150.0f))));
            (k ? py1 : py0) = py;
        }
        pxH = py0 - py1;
        return best;
    };
    struct Door { const char* from; float x0, y0, x1, y1; const char* toRoom; const char* toMap; float sx, sy; int need; };
    const Door doors[] = {
        {"101",   2.2f,  3.5f, 3.4f,  3.95f, "102_A",   "hall.png",  0.9f, 2.7f,  0},//101 -> hall
        {"hall",  0.2f,  2.1f, 0.65f, 3.0f,  "101-A",   "101.png",   2.8f, 3.2f,  0},//hall -> 101
        {"hall",  3.05f, 11.7f, 3.5f, 12.8f, "ADMIN-A", "admin.png", 0.9f, 3.1f,  1},//hall -> admin, needs the basic card
        {"admin", 0.1f,  2.6f, 0.6f,  3.6f,  "102_B",   "hall.png",  2.9f, 12.2f, 0},//admin -> hall
        {"hall",  1.2f,  13.4f, 2.4f, 13.95f, "FIREBAY-B", "firebay.png", 0.8f, 2.5f, 2},//hall -> fire bay, needs card 2
        {"firebay", 0.2f, 1.7f, 0.65f, 3.3f, "102_B",   "hall.png",  1.8f, 13.0f, 0},//fire bay -> hall
        {"firebay", 10.8f, 9.2f, 12.0f, 9.85f, "",      "",          0.0f, 0.0f,  0},//the real exit
    };
    int cardLevel = 0;//doctor gives 1, the pc makes it 2. set 0 to test the lock
    //F at a door plays its animation, then switches room
    const std::string doorsRoot = resDir("doors", TOFU_DOORS_DIR);
    const char* doorAnim[] = { "ward", "ward", "admin", "office", "exit", "exit", "exit" };
    std::string doorDir;
    const float doorFps = 12.0f;
    int nearDoor = -1;
    int doorPending = -1;
    float doorTime = 0;
    int doorFrame = -1;
    int doorFrames = 0;
    MTL::Texture* doorTex = nullptr;
    const uint8_t blackPx[4] = { 0, 0, 0, 255 };
    MTL::Texture* blackTex = makeUploadTexture(device, MTL::PixelFormatRGBA8Unorm, 1, 1, blackPx, 4);
    auto doorFile = [&](int n) {
        char b[16]; snprintf(b, sizeof b, "%04d", n);
        std::string base = doorDir + "/" + b;
        return std::filesystem::exists(base + ".jpg") ? base + ".jpg" : base + ".png";
    };
    auto pic = [&](const std::string& name) {//hall shots without the herb once its taken
        return bag.hall && std::filesystem::exists(dir + "/" + name + "_noherb_camera.json") ? name + "_noherb" : name;
    };
    auto switchRoom = [&](const std::string& name, const World& w, float sx, float sy) {
        if (!loadRoom(pic(name))) return;//keep old room if load fails
        curRoom = name;
        updateCamera();
        camFwd = flat(simd::float4{ -cam.cameraToWorld.columns[2].x, -cam.cameraToWorld.columns[2].y, 0, 0 });
        camRight = flat(cam.cameraToWorld.columns[0]);
        world = w;
        float fz = estimateFloorZ(cam, depth);
        printf("floor z for %s: %.3f\n", name.c_str(), fz);
        player.x = sx; player.y = sy;
        charPos = simd::float3{ sx, sy, fz };
    };
    charPos.x = player.x; charPos.y = player.y;
    float animTime = 0, timeScale = 1.0f;
    int forcedClip = 0;//0 auto, 1 idle, 2 walk
    bool bindPose = false;
    MTL::CullMode cullMode = MTL::CullModeNone;//C toggles back face culling
    float footBias = 0.03f;//metres, - and = change it
    float charScale = 1.00f;//room is bigger than real life, comma and period change it
    float charLight = 1.0f;//; and ' change it
    int frameNo = 0;
    Uint64 lastTick = SDL_GetPerformanceCounter();
    bool showDepth = false;//key D
    bool showMarkers = false;//key M
    bool showTriangle = false;//key T

    bool running = true; //a flag that controls the loop
    bool runOn = false;
    const std::vector<Npc> npcs0 = npcs;
    const float yaw0 = player.yaw;
    auto mustKill = [&]() { return flagOf(story, "genOn") && boss.st != BossState::Dead; };//generator on and he is still alive, nobody leaves
    auto dropTalk = [&]() {//whatever was being said or opened stops
        story.active = false; story.staging = false; story.done.clear();
        beats.walk = false; beats.t = 0; stage = Stage{}; talk = Talk{};
        amb.pc = amb.wantPc = amb.door = false;
        doorPending = -1; wantAttack = false;
        audio.stopGame(); sfx.fresh = true;
    };
    //back to how it was when he walked in here
    auto retryRoom = [&]() {
        dropTalk();
        resetCombat(hero, foes, npcs);
        gun = Gun{};
        gun.mag = gunAt.mag; gun.spare = gunAt.spare;
        gun.spare += std::max(0, 12 - gun.mag - gun.spare);//always enough left to finish the boss
        const bool back = bag.hall != bagAt.hall;
        bag = bagAt;
        if (back) loadRoom(pic(curRoom));
        player.x = entryX; player.y = entryY;
        if (curRoom.rfind("FIREBAY", 0) == 0) {//the fight starts over
            boss = Boss{}; boss.healTaken = bag.bay; boss.ammoTaken = bag.ammo;
            for (const char* f : { "pipe1", "pipe2", "pipe3", "pipe4", "cratesA", "cratesB", "genOn", "bossUpSaid", "choice" }) story.flags[f] = 0;
            for (Npc& n : npcs) if (n.name == "boss") { n.x = 6.8f; n.y = 5.6f; bossSet(boss, n, BossState::Listen, "listen"); }
        }
    };
    auto newGame = [&]() {
        dropTalk();
        story.flags.clear();
        for (size_t i = npcs0.size(); i < npcs.size(); i++) npcRelease(npcs[i]);//the ones that walked in later
        npcs = npcs0;
        foes.clear();
        for (size_t i = 0; i < npcs.size(); i++) if (npcs[i].name == "zombie") foes.push_back(makeFoe(npcs[i], i));
        beats = Beats{}; amb = Ambush{}; boss = Boss{}; hero = Fighter{};
        gun = gunAt = Gun{}; bag = bagAt = Bag{}; bagT = 0;
        cardLevel = 0; held = 0; runOn = false; ended = false;
        entryX = 2.2f; entryY = 3.3f;
        switchRoom("101-A", mapWorld("101.png", -1.0f, -1.0f), entryX, entryY);
        player.yaw = yaw0;
    };
    const float runMul = 2.85f;//run speed over walk speed
    SDL_Event event;//tracks whatever happened
    {
    int walk = 0;
    for (uint8_t c : world.map.wall) walk += (c == 0);
    printf("map %d x %d, walkable cells %d\n", world.map.w, world.map.h, walk);
    float px = player.x, py = player.y;
    printf("at spawn: here %d, +x %d, -x %d, +y %d, -y %d (r=0.05)\n",
           (int)blocked(world, px, py, 0.05f),
           (int)blocked(world, px + 0.2f, py, 0.05f), (int)blocked(world, px - 0.2f, py, 0.05f),
           (int)blocked(world, px, py + 0.2f, 0.05f), (int)blocked(world, px, py - 0.2f, 0.05f));
}
    while(running){//each pass is one frame
        dispatch_semaphore_wait(frameSem, DISPATCH_TIME_FOREVER);
        Uint64 nowTick = SDL_GetPerformanceCounter();
        float dt = std::min((float)(nowTick - lastTick) / (float)SDL_GetPerformanceFrequency(), 0.1f);
        lastTick = nowTick;
        if (ended && !story.active && menu.at == Screen::Play && doorPending >= 0 && doorTime >= (doorFrames > 0 ? doorFrames / doorFps : 0.5f)) {
            menu.ending = flagOf(story, "ending");
            menuGo(menu, Screen::End);
        }
        menuTick(menu, audio, dt);
        if (menu.at != Screen::Play) dt = 0;//time stands still behind the menus
        storyUpdate(story, dt);
        {//fire bay picture follows the flags
            std::set<std::string> on;
            for (int i = 1; i <= 4; i++) if (flagOf(story, "pipe" + std::to_string(i))) { on.insert("pipe_" + std::to_string(i) + "_burst"); on.insert("pipe_" + std::to_string(i) + "_fire"); }
            if (flagOf(story, "cratesA")) on.insert("crates_A_smashed");
            if (flagOf(story, "cratesB")) on.insert("crates_B_smashed");
            if (flagOf(story, "genOn")) on.insert("power_on");
            if (on != layers.on) {
                layers.on = on;
                if (layers.active() && layers.room == curRoom) {
                    const std::vector<uint8_t>& px = layers.stack();
                    colorTex->release();
                    colorTex = makeUploadTexture(device, MTL::PixelFormatRGBA8Unorm, layers.w, layers.h, px.data(), (size_t)layers.w * 4);
                    if (crateTag() != depthTag) {
                        depth = crateDepth(curRoom);
                        depthImgTex->release();
                        depthImgTex = makeUploadTexture(device, MTL::PixelFormatR32Float, cam.width, cam.height, depth.data(), (size_t)cam.width * sizeof(float));
                    }
                }
            }
        }
        if (doorPending >= 0) {
            doorTime += dt;
            const Door& dd = doors[doorPending];
            float animLen = doorFrames > 0 ? doorFrames / doorFps : 0.5f;
            int fi = doorFrames > 0 ? std::min((int)(doorTime * doorFps), doorFrames - 1) : -1;
            if (fi >= 0 && fi != doorFrame) {
                int iw = 0, ih = 0, ich = 0;
                stbi_uc* fpx = stbi_load(doorFile(fi + 1).c_str(), &iw, &ih, &ich, 4);
                if (fpx) {
                    if (doorTex) doorTex->release();
                    doorTex = makeUploadTexture(device, MTL::PixelFormatRGBA8Unorm, iw, ih, fpx, (size_t)iw * 4);
                    stbi_image_free(fpx);
                }
                doorFrame = fi;
            }
            if (amb.door && !amb.said && doorTime > animLen * 0.75f) { amb.said = true; startScene(story, "ambush"); }//once its wide open
            if (doorTime >= animLen && !ended) {//the last door stays open
                doorPending = -1;
                if (doorTex) { doorTex->release(); doorTex = nullptr; }
                if (amb.door) amb.door = false;//it opened by itself, he stays where he is
                else { if (std::string(dd.toRoom) == "FIREBAY-B" && !layers.packs.count("FIREBAY-A")) loadRoom("FIREBAY-A");//so the first camera cut doesnt hitch
                    switchRoom(dd.toRoom, mapWorld(dd.toMap, -1.0f, -1.0f), dd.sx, dd.sy); entryX = dd.sx; entryY = dd.sy; bagAt = bag; gunAt = gun; }
                nearDoor = -1;
            }
        }
        bool moving = false, sprint = false, aiming = false, turning = false;
        int side = 0;
        static bool lockedDoor = false;
                {
            const Uint8* ks = SDL_GetKeyboardState(nullptr);
            auto key = [&](int a, int b) { return ks[a] || ks[b] ? 1.0f : 0.0f; };//wasd or arrows
            Input in{ key(SDL_SCANCODE_A, SDL_SCANCODE_LEFT) - key(SDL_SCANCODE_D, SDL_SCANCODE_RIGHT), key(SDL_SCANCODE_W, SDL_SCANCODE_UP) - key(SDL_SCANCODE_S, SDL_SCANCODE_DOWN) };
            if (amb.pc) in = Input{ 0, 0 };//typing, not walking
            aiming = held == 1 && !amb.pc && ks[SDL_SCANCODE_SPACE] && !storyBlocks(story) && doorPending < 0 && !hero.dead && !npcEdit;
            turning = in.turn != 0;
            if (aiming) in.move = 0;//plants his feet, A/D still turn
            side = (int)in.turn;
            if (aiming && boss.target >= 0 && curRoom.rfind("FIREBAY", 0) == 0) in.turn = 0;//A/D pick the target in there
            bool weak = hero.hp <= weakHp;
            if (runOn && runClip && !weak && in.move > 0) in.move *= runMul;
            if (npcEdit && !npcs.empty()) {
                Npc& e = npcs[npcSel % npcs.size()];
                float mx = (float)(ks[SDL_SCANCODE_L] - ks[SDL_SCANCODE_J]), my = (float)(ks[SDL_SCANCODE_I] - ks[SDL_SCANCODE_K]);
                e.x += (camRight.x * mx + camFwd.x * my) * dt;
                e.y += (camRight.y * mx + camFwd.y * my) * dt;
                e.zOff += (float)(ks[SDL_SCANCODE_U] - ks[SDL_SCANCODE_O]) * 0.5f * dt;
                e.yaw += (float)(ks[SDL_SCANCODE_W] - ks[SDL_SCANCODE_Q]) * 1.5f * dt;
                e.scale = std::max(0.3f, e.scale + (float)(ks[SDL_SCANCODE_X] - ks[SDL_SCANCODE_Z]) * 0.2f * dt);
                in = Input{ 0, 0 };
            }
            if (!storyBlocks(story) && doorPending < 0 && !fighterBusy(hero)) updatePlayer(world, player, in, dt);
            //hall cameras, leave one when he gets near the frame edge, take a bigger one that sees him well
            const bool inBay = curRoom.rfind("FIREBAY", 0) == 0;
            const std::vector<HallCam>& cams = inBay ? bayCams : hallCams;
            int hc = -1;
            for (int i = 0; i < (int)cams.size(); i++) if (curRoom == cams[i].name) hc = i;
            if (hc >= 0) {
                float hgt = 2.0f * charScale, curH = 0;
                float curS = camScore(cams[hc].cam, player.x, player.y, charPos.z, hgt, curH);
                int pick = -1; float pickH = 0;
                const bool looks = inBay && bayLooks(boss, aiming);
                if (looks) { for (int i = 0; i < (int)cams.size(); i++) if (i != hc && cams[i].name == bayCam(boss.target)) pick = i; }
                else for (int i = 0; i < (int)cams.size(); i++) {
                    if (i == hc) continue;
                    float h = 0, sc = camScore(cams[i].cam, player.x, player.y, charPos.z, hgt, h);
                    bool want = curS < 30.0f ? sc >= 30.0f : (sc >= 100.0f && h > curH * 1.3f);
                    if (want && h > pickH) { pick = i; pickH = h; }
                }
                if (pick >= 0) switchRoom(cams[pick].name, mapWorld(inBay ? "firebay.png" : "hall.png", -1.0f, -1.0f), player.x, player.y);
            }
            {
                static bool wasInDoor = false;
                bool inDoor = false;
                lockedDoor = false;
                const std::string grp = curRoom == "101-A" ? "101" : (curRoom == "ADMIN-A" ? "admin" : (curRoom.rfind("FIREBAY", 0) == 0 ? "firebay" : "hall"));
                nearDoor = -1;
                for (const Door& d : doors) {
                    if (grp != d.from) continue;
                    if (player.x < d.x0 || player.x > d.x1 || player.y < d.y0 || player.y > d.y1) continue;
                    inDoor = true;
                    if (std::string(d.toRoom).empty()) {//exit
                        if (!wasInDoor) printf("exit door\n");
                        break;
                    }
                    if (cardLevel < d.need) {
                        lockedDoor = true;
                        if (!wasInDoor) printf("locked, needs card level %d\n", d.need);
                        break;
                    }
                    nearDoor = (int)(&d - doors);
                    break;
                }
                wasInDoor = inDoor;
                amb.nearPc = grp == "admin" && amb.step == 0 && player.x > 1.5f && nearDoor < 0;
                auto spawnZombie = [&](Actor& who, float size, const char* room, float x, float y, float yaw, float wait) {
                    Actor& body = who.ok ? who : zombieActor;
                    if (!body.ok) return;
                    npcs.push_back(makeNpc(device, &body, "zombie", room, x, y, 0.0f, yaw, who.ok ? size : 0.9f, false));
                    foes.push_back(makeFoe(npcs.back(), npcs.size() - 1));
                    foeSet(foes.back(), npcs.back(), FoeState::Cool, "idle");
                    foes.back().awake = true;
                    printf("ambush: zombie in %s at %.1f %.1f, %zu npcs\n", room, x, y, npcs.size());
                    foes.back().t = -wait;//stands there a moment before coming at him
                };
                {
                    static bool hadGun = false;
                    beatTick(beats, story, grp, !foes.empty() && foes[0].st == FoeState::Dead, amb.step >= 3, doorPending >= 0 || amb.pc || amb.wantPc || hero.dead || fighterBusy(hero), dt);
                    if (beats.walk) {
                        story.staging = true;
                        if (stageWalk(stage, world, player, dt)) { beats.walk = false; story.staging = false; startScene(story, beats.next); }
                    }
                    if (story.done == "ending_cop" && !ended) {
                        ended = true;
                        doorDir = doorsRoot + "/exit"; doorFrames = 0;
                        while (std::filesystem::exists(doorFile(doorFrames + 1))) doorFrames++;
                        doorPending = 0; doorTime = 0; doorFrame = -1;
                    }
                    cardLevel = std::max(cardLevel, flagOf(story, "cardLevel"));
                    bool has = flagOf(story, "hasGun") != 0;
                    if (has && !hadGun) { held = 1; bagMsg = "Pistol obtained. Press G to switch with the scalpel."; bagT = 8; }//takes it straight away
                    hadGun = has;
                }
                switch (ambushTick(amb, story, grp, doorPending >= 0, dt)) {
                case AmbushDo::OpenDoor:
                    printf("ambush: door opens\n");
                    cardLevel = 2;
                    for (int i = 0; i < (int)(sizeof(doors) / sizeof(doors[0])); i++) if (std::string(doors[i].from) == "admin") doorPending = i;
                    doorDir = doorsRoot + "/" + doorAnim[doorPending];
                    doorFrames = 0;
                    while (std::filesystem::exists(doorFile(doorFrames + 1))) doorFrames++;
                    doorTime = 0; doorFrame = -1;
                    break;
                case AmbushDo::SpawnAdmin: spawnZombie(adminActor, 1.05f, "admin", 0.6f, 3.1f, 1.57f, 0.5f); break;
                case AmbushDo::SpawnHall:
                    spawnZombie(policeActor, 0.93f, "hall", 1.7f, 9.0f, 2.8f, 0.4f);
                    spawnZombie(yakuActor, 0.92f, "hall", 2.6f, 7.4f, 3.1f, 0.0f);
                    startScene(story, "hall_two");
                    break;
                case AmbushDo::Nothing: break;
                }
                static int lastNear = -2;
                if (nearDoor != lastNear) {
                    SDL_SetWindowTitle(window, nearDoor >= 0 ? "Camisado    [F] open door" : "Camisado");
                    lastNear = nearDoor;
                }
            }
            if (!foes.empty()) { const Npc& d = npcs[foes[0].npc]; talkReach(talk, story, world, player, d.x, d.y, d.yaw, d.scale * charScale, dt); }
            moving = in.move != 0 && !storyBlocks(story) && doorPending < 0;
            if (stage.moved || talk.moved) moving = true;
            sprint = moving && !stage.on && !talk.moved && runOn && runClip && !weak && in.move > 0;
            talkTick(talk, ch, story, !moving && !aiming && !hero.clip && !hero.dead && doorPending < 0 && !amb.pc && !story.staging, dt);
            if (holdsCard(talk)) cardLevel = std::max(cardLevel, 1);
            charPos.x = player.x; charPos.y = player.y;
            charYaw = player.yaw + 1.5707963f;//model front is -y, game forward is +x at yaw 0, hence .: a quarter turn
        }
        //open the pool

        sfxTick(sfx, audio, SfxIn{ story, hero, ch, gun, amb, boss, foes, npcs, bag, player, cam,
                                   curRoom == "101-A" ? "101" : curRoom == "ADMIN-A" ? "admin" : curRoom.rfind("FIREBAY", 0) == 0 ? "firebay" : "hall",
                                   doorPending >= 0 ? doorAnim[doorPending] : nullptr, cardLevel, dt, ended }, std::string(resDir("assets", TOFU_ASSETS_DIR)) + "/voice");
        NS::AutoreleasePool* pool = NS::AutoreleasePool::alloc()->init();
        //ask the layer for next drawable
        CA::MetalDrawable* drawable = metalLayer->nextDrawable();
        if(drawable){//asking layer for a texture to draw onto, if app is minimised or gpu crashes, no drawable is available and frame can be safely skipped
            //drawing code
            float t = SDL_GetTicks()/1000.0f;
            double red = (std::sin(t)+1.0)*0.5;
            double green = (std::sin(t + 2.094f) + 1.0) * 0.5;
            double blue  = (std::sin(t + 4.188f) + 1.0) * 0.5;
            MTL::RenderPassDescriptor* pass = MTL::RenderPassDescriptor::renderPassDescriptor();
            MTL::RenderPassColorAttachmentDescriptor* colorAttachment = pass->colorAttachments()->object(0);
            colorAttachment->setTexture(drawable->texture()); //draw into the drawable
            colorAttachment->setLoadAction(MTL::LoadActionClear);// fill it with color at start
            colorAttachment->setStoreAction(MTL::StoreActionStore); //keep the result at end
            if (kMSAA > 1) {//draw into the msaa texture, resolve into the drawable
                colorAttachment->setTexture(msaaColorTex);
                colorAttachment->setResolveTexture(drawable->texture());
                colorAttachment->setStoreAction(MTL::StoreActionMultisampleResolve);
            }
            //black bars instead of rainbow while room is on
            colorAttachment->setClearColor(MTL::ClearColor(0.0, 0.0, 0.0, 1.0));
            pass->depthAttachment()->setTexture(depthTex);
            pass->depthAttachment()->setLoadAction(MTL::LoadActionClear);
            pass->depthAttachment()->setClearDepth(0.0);
            pass->depthAttachment()->setStoreAction(MTL::StoreActionDontCare);
            MTL::CommandBuffer* cb = queue->commandBuffer();
            MTL::RenderCommandEncoder* enc = cb->renderCommandEncoder(pass);

            //letterbox + bg + cubes
            //biggest rect w/ image aspect that fits
            double winAspect = (double)pw / (double)ph;
            double vw, vh;
            if (winAspect > imgAspect) { vh = ph; vw = ph * imgAspect; }
            else                       { vw = pw; vh = pw / imgAspect; }
            const MTL::Viewport whole{ (pw - vw) * 0.5, (ph - vh) * 0.5, vw, vh, 0.0, 1.0 };
            {//zoom, the viewport gets bigger than the window and whatever is outside is cut off
                BayView to{ cam.width * 0.5f, cam.height * 0.5f, 1 };
                bool bay = curRoom.rfind("FIREBAY", 0) == 0 && doorPending < 0 && !ended;
                if (bay) for (const Npc& n : npcs) if (n.name == "boss") to = bayWant(cam, boss, n, story, player.x, player.y, charPos.z, aiming);
                float k = !bay || viewRoom != curRoom ? 1.0f : 1.0f - std::exp(-dt * (aiming ? 7.0f : 3.0f));
                viewRoom = curRoom;
                bayView.x += (to.x - bayView.x) * k; bayView.y += (to.y - bayView.y) * k; bayView.zoom += (to.zoom - bayView.zoom) * k;
                const double z = bayView.zoom;
                const double ox = std::clamp(bayView.x / cam.width * z - 0.5, 0.0, z - 1.0), oy = std::clamp(bayView.y / cam.height * z - 0.5, 0.0, z - 1.0);
                enc->setViewport(MTL::Viewport{ whole.originX - ox * vw, whole.originY - oy * vh, vw * z, vh * z, 0.0, 1.0 });
                const NS::UInteger bx = (NS::UInteger)std::max(0.0, whole.originX), by = (NS::UInteger)std::max(0.0, whole.originY);
                enc->setScissorRect(MTL::ScissorRect{ bx, by, std::min((NS::UInteger)vw, (NS::UInteger)pw - bx), std::min((NS::UInteger)vh, (NS::UInteger)ph - by) });
            }

            //bg, colour or depth view
            //colour view also writes the rooms depth (prefill), depth view doesnt
            enc->setRenderPipelineState(showDepth ? bgDepthPSO : bgPSO);
            enc->setDepthStencilState(showDepth ? dssBg : dssPrefill);
            struct { float nearZ, farZ, bias, pad; } pc = { cam.nearZ, cam.farZ, footBias, 0 };
            enc->setFragmentBytes(&pc, sizeof(pc), 0);
            enc->setFragmentTexture(doorPending >= 0 ? (doorTex ? doorTex : blackTex) : colorTex, 0);
            enc->setFragmentTexture(depthImgTex, 1);
            enc->drawPrimitives(MTL::PrimitiveTypeTriangle, NS::UInteger(0), NS::UInteger(3));

            //cubes
            if (showMarkers && doorPending < 0) {
                enc->setRenderPipelineState(cubePSO);
                enc->setDepthStencilState(dss);
                enc->setVertexBuffer(vbuf, 0, 0);
                for (int i = 0; i < 2; i++) {
                    simd::float4x4 mvp = P * V * markerM[i];
                    enc->setVertexBytes(&mvp, sizeof(mvp), 1);
                    enc->drawIndexedPrimitives(MTL::PrimitiveTypeTriangle, NS::UInteger(36),
                                               MTL::IndexTypeUInt16, ibuf, NS::UInteger(0));
                }
                for (size_t i = 0; i < boxCubes.size(); i++) {
                    simd::float4x4 mvp = P * V * boxCubes[i];
                    enc->setVertexBytes(&mvp, sizeof(mvp), 1);
                    enc->drawIndexedPrimitives(MTL::PrimitiveTypeTriangle, NS::UInteger(36),
                                               MTL::IndexTypeUInt16, ibuf, NS::UInteger(0));
                }
            }
            //character: palette from the animation, drawn with greater test against the prefilled depth
            if (haveChar && doorPending < 0) {
                const Clip* cur = hero.clip ? hero.clip : bindPose ? nullptr
                                : forcedClip == 1 ? idleClip
                                : forcedClip == 2 ? walkClip
                                : (moving ? (sprint ? runClip : hero.hp <= weakHp && weakWalk ? weakWalk : walkClip)
                                          : talk.clip ? talk.clip : aiming && aimClip ? aimClip : hero.hp <= weakHp && weakIdle ? weakIdle : idleClip);
                animTime += dt * timeScale;
                evaluateBlended(ch.skeleton, heroBlend, cur, hero.clip ? poseTime(hero) : talk.clip && cur == talk.clip ? talk.t : animTime, dt, palette);
                int slot = frameNo % 3;
                uploadPalette(chGpu, slot, palette);
                CharFrame cf;
                cf.viewProj = P * V;
                simd::float4x4 sc = matrix_identity_float4x4;
                sc.columns[0].x = sc.columns[1].y = sc.columns[2].z = charScale;
                cf.model = translate(charPos) * rotateZ(charYaw) * sc * gltfToWorld();
                cf.lightDir = simd::float4{ -0.3f, -0.4f, -0.85f, charLight * (gun.flash > 0 ? 1.8f : 1.0f) };//w is brightness
                enc->setDepthStencilState(dss);
                drawCharacter(enc, chGpu, ch, cf, slot, cullMode);
                const bool empty = handsFree(talk, story);
                Actor& w = empty ? cardGfx : held == 1 ? gunGfx : knifeGfx;
                if ((!empty || holdsCard(talk)) && w.ok && w.asset.skeleton.parent.size() == ch.skeleton.parent.size()) {//same skeleton, so his palette moves it
                    CharacterGPU g = w.gpu;
                    for (int i = 0; i < 3; i++) g.palette[i] = chGpu.palette[i];
                    drawCharacter(enc, g, w.asset, cf, slot, MTL::CullModeNone);
                    if (gun.flash > 0 && held == 1 && flashGfx.ok) {
                        CharacterGPU fg = flashGfx.gpu;
                        for (int i = 0; i < 3; i++) fg.palette[i] = chGpu.palette[i];
                        CharFrame ff = cf; ff.lightDir.w = 14.0f;//way over bright so the shader blows it out
                        drawCharacter(enc, fg, flashGfx.asset, ff, slot, MTL::CullModeNone);
                    }
                }
            }
            if (doorPending < 0) {
                const std::string grp = curRoom == "101-A" ? "101" : (curRoom == "ADMIN-A" ? "admin" : (curRoom.rfind("FIREBAY", 0) == 0 ? "firebay" : "hall"));
                int nslot = frameNo % 3;
                if (!storyBlocks(story)) {
                    bool shot = gunTick(gun, hero, foes, npcs, ch, player, world, grp, dt, aiming, turning, wantAttack && held == 1);
                    combatTick(hero, foes, npcs, ch, player, world, grp, dt, wantAttack && held == 0);
                    if (grp == "firebay") for (Npc& n : npcs) if (n.name == "boss") {
                        if (!boss.intro && !story.active) {
                            if (!flagOf(story, "bossSeen")) { story.flags["bossSeen"] = 1; startScene(story, "firebay_intro"); }
                            else { boss.intro = true; if (!flagOf(story, "bossBlind")) { story.flags["bossBlind"] = 1; startScene(story, "boss_blind"); } }
                        }
                        auto say = [&](const char* flag, const char* scene) {
                            if (story.active || hero.dead || flagOf(story, flag)) return;
                            story.flags[flag] = 1; startScene(story, scene);
                        };
                        if (boss.risen && bossUp(boss)) say("bossUpSaid", "boss_up");
                        if (boss.power >= bossTune::powerUp && !bossUp(boss)) say("choice", "power_choice");
                        BossIn bi;
                        bi.moving = moving; bi.running = sprint; bi.aiming = aiming; bi.side = side; bi.shot = shot;
                        bossTick(boss, n, hero, gun, story, ch, player, world, dt, bi);
                    }
                }
                wantAttack = false;
                if (hero.dead && !hero.told) { hero.told = true; startScene(story, "you_died"); }
                for (Npc& n : npcs) {
                    npcUpdate(n, dt, n.randomClips && story.active && story.cur->lines[story.idx].who == "Cop");
                    if (!n.on || n.room != grp) continue;
                    enc->setDepthStencilState(dss);
                    float lit = charLight * (gun.flash > 0 ? 1.5f : 1.0f);
                    if (n.name == "boss") lit *= (1.0f - 0.25f * boss.burns) * (boss.spark > 0 ? 2.5f : 1.0f);//chars a bit more with every burn
                    npcDraw(enc, n, P * V, charPos.z, charScale, lit, nslot, cullMode);
                }
            }
            frameNo++;

      
            if (showTriangle) {
                enc->setRenderPipelineState(pso);
                enc->setDepthStencilState(dss);
                enc->drawPrimitives(MTL::PrimitiveTypeTriangle, NS::UInteger(0), NS::UInteger(3));
            }
            enc->setViewport(whole);
            if (menuCover(menu)) if (MTL::Texture* mp = menuPicture(menuGfx, menu)) {
                enc->setCullMode(MTL::CullModeNone);
                enc->setRenderPipelineState(bgPSO);
                enc->setDepthStencilState(dssPrefill);
                enc->setFragmentBytes(&pc, sizeof(pc), 0);
                enc->setFragmentTexture(mp, 0);
                enc->setFragmentTexture(depthImgTex, 1);
                enc->drawPrimitives(MTL::PrimitiveTypeTriangle, NS::UInteger(0), NS::UInteger(3));
            }//text doesnt zoom
            if (txt.ok && !menuCover(menu)) {
                textBegin(enc, txt);
                if (cardLevel > 0 && !ended) pixLabel(enc, txt, menuGfx, 8, 4, "CARD LV" + std::to_string(cardLevel), false, 0.8f, 0.85f, 0.85f);
                if (nearDoor >= 0 && doorPending < 0 && !storyBlocks(story)) {
                    pixLabel(enc, txt, menuGfx, 0, 312, "[F] open door", true, 0.95f, 0.95f, 0.9f);
                }
                if (!ended) pixLabel(enc, txt, menuGfx, 8, 18, "HP " + std::to_string((int)hero.hp), false, 0.8f, 0.85f, 0.85f);
                if (bag.herbs > 0 && !ended) pixLabel(enc, txt, menuGfx, 8, held == 1 ? 46 : 32, "HERB " + std::to_string(bag.herbs) + (hero.hp < tune::cHp ? "  [Q] use" : ""), false, 0.5f, 1.0f, 0.6f);
                if (bagT > 0) { bagT -= dt; pixLabel(enc, txt, menuGfx, 0, 294, bagMsg, true, 0.5f, 1.0f, 0.6f); }
                if (curRoom.rfind("102", 0) == 0 && nearHerb(bag, player) && doorPending < 0 && !hero.dead && !story.active) pixLabel(enc, txt, menuGfx, 0, 312, "[F] take herb", true, 0.95f, 0.95f, 0.9f);
                if (held == 1 && !ended) pixLabel(enc, txt, menuGfx, 8, 32, "AMMO " + std::to_string(gun.mag) + " / " + std::to_string(gun.spare), false, 0.8f, 0.85f, 0.85f);
                if (curRoom.rfind("FIREBAY", 0) == 0 && doorPending < 0 && !hero.dead) {
                    if (boss.noise > 0.3f) pixLabel(enc, txt, menuGfx, 8, 60, boss.noise > 0.7f ? "TOO LOUD" : "noise", false, 0.95f, 0.45f, 0.3f);
                    if (boss.st == BossState::Roar) pixLabel(enc, txt, menuGfx, 0, 276, "MOVE", true, 0.95f, 0.45f, 0.3f);
                    if (aiming && boss.target >= 0) {
                        const bool him = boss.target == 4;
                        simd::float3 at = him ? simd::float3{ 0, 0, charPos.z + 1.5f } : kPipeMark[boss.target];
                        bool now = false;//he is standing where this pipe would get him
                        for (const Npc& n : npcs) if (n.name == "boss") {
                            if (him) { at.x = n.x; at.y = n.y; }
                            else now = bossUp(boss) && std::hypot(n.x - kFlame[boss.target].x, n.y - kFlame[boss.target].y) < bossTune::fireR;
                        }
                        simd::float2 q{ -999, 0 };
                        bayText(cam, bayView, at, kUiW, kUiH, q);
                        const char* m = him ? (boss.burns < 2 ? "[ BAIT ]" : "[ SHOOT ]") : now ? "[ NOW ]" : "[ PIPE ]";
                        const bool red = now || (him && boss.burns >= 2);
                        pixLabel(enc, txt, menuGfx, q.x - pixWidth(menuGfx, m, 1.33f) * 0.5f, q.y - 7, m, false, 1.0f, red ? 0.35f : 0.85f, red ? 0.25f : 0.5f);
                        pixLabel(enc, txt, menuGfx, 0, 336, "[A] [D] switch target", true, 0.6f, 0.6f, 0.58f);
                    }
                    BossUse u = bossUse(boss, story, player);
                    auto tag = [&](simd::float3 at, const char* m) {
                        simd::float2 q;
                        if (bayText(cam, bayView, at, kUiW, kUiH, q)) pixLabel(enc, txt, menuGfx, q.x - pixWidth(menuGfx, m, 1.33f) * 0.5f, q.y - 7, m, false, 0.5f, 1.0f, 0.6f);
                    };
                    if (!boss.healTaken && (bag.herbs == 0 || hero.hp <= 60)) tag(simd::float3{ 12.7f, 2.4f, charPos.z + 1.2f }, "[ HERB ]");
                    if (!boss.ammoTaken && gun.mag + gun.spare <= 8) tag(simd::float3{ kAmmo.x, kAmmo.y, charPos.z + 0.6f }, "[ AMMO ]");
                    const char* say = u == BossUse::Heal ? "[F] take herb" : u == BossUse::Ammo ? "[F] take ammo" : u == BossUse::Gen ? "[F] start generator" : u == BossUse::Exit ? "[F] leave" : nullptr;
                    const bool stillAlive = u == BossUse::Exit && mustKill();
                    if (stillAlive) { say = nullptr; pixLabel(enc, txt, menuGfx, 0, 312, "Locked. Kill it first, or it will come after you.", true, 0.95f, 0.45f, 0.3f); }
                    if (say && !story.active) pixLabel(enc, txt, menuGfx, 0, 312, say, true, 0.95f, 0.95f, 0.9f);
                    if (flagOf(story, "genOn") && boss.power < bossTune::powerUp) pixLabel(enc, txt, menuGfx, 0, 20, "EXIT POWER " + std::to_string((int)(boss.power / bossTune::powerUp * 100)) + "%", true, 0.6f, 1.0f, 0.7f);
                }
                
                if (amb.nearPc && !amb.pc && doorPending < 0 && !story.active) pixLabel(enc, txt, menuGfx, 0, 312, "[F] use computer", true, 0.95f, 0.95f, 0.9f);
                if (hero.dead && !story.active) pixLabel(enc, txt, menuGfx, 0, 180, "You died. Press Enter.", true, 0.8f, 0.25f, 0.2f);
                if (hero.canShove) pixLabel(enc, txt, menuGfx, 0, 294, "[X] push away", true, 0.95f, 0.75f, 0.6f);
                if (amb.pc) {
                    pixLabel(enc, txt, menuGfx, 0, 236, "PASSWORD", true, 0.55f, 0.85f, 0.6f);
                    std::string row = amb.wrong > 0 ? "ACCESS DENIED" : amb.typed + ((SDL_GetTicks() / 400) % 2 ? "_" : " ");
                    if (amb.wrong > 0) pixLabel(enc, txt, menuGfx, 0, 254, row, true, 0.9f, 0.3f, 0.25f);
                    else pixLabel(enc, txt, menuGfx, 0, 254, row, true, 0.75f, 1.0f, 0.8f);
                    pixLabel(enc, txt, menuGfx, 0, 336, "[Enter] ok    [Esc] leave", true, 0.6f, 0.6f, 0.58f);
                }
                drawStory(enc, txt, story, SDL_GetTicks() / 1000.0f);
            }
            menuDraw(enc, txt, menuGfx, menu);
            enc->endEncoding();
            cb->presentDrawable(drawable);
            cb->addCompletedHandler( [ frameSem ](MTL::CommandBuffer*){ dispatch_semaphore_signal(frameSem);} );
            cb->commit();
        }
        else {
           dispatch_semaphore_signal(frameSem);
       }
        pool->release();
        while(SDL_PollEvent(&event)){ //& passes the reference, checks whether anything happened since last time, returns true if yes
            if(event.type == SDL_QUIT) running = false;
            if(event.type == SDL_KEYDOWN && menu.at != Screen::Play){
                if(event.key.repeat) continue;
                switch(menuKey(menu, event.key.keysym.sym, audio)){
                case MenuDo::Room: retryRoom(); break;
                case MenuDo::Over: case MenuDo::ToTitle: newGame(); break;
                case MenuDo::Quit: running = false; break;
                default: break;
                }
                continue;
            }
            if(amb.pc && event.type == SDL_KEYDOWN){ if(!event.key.repeat || event.key.keysym.sym == SDLK_BACKSPACE) pcKey(amb, story, (int)event.key.keysym.sym, ((event.key.keysym.mod & KMOD_SHIFT) != 0) != ((event.key.keysym.mod & KMOD_CAPS) != 0)); continue; }//the pc eats every key while its open
            if (kDebug && event.type == SDL_KEYDOWN && !event.key.repeat && (SDL_GetModState() & KMOD_GUI)) {//cmd + enter + 3 wins the fight in this room, for testing
                const Uint8* ks = SDL_GetKeyboardState(nullptr);
                if (ks[SDL_SCANCODE_RETURN] && ks[SDL_SCANCODE_3] && !hero.dead && doorPending < 0) {
                    const bool bay = curRoom.rfind("FIREBAY", 0) == 0;
                    const std::string grp = bay ? "firebay" : curRoom == "101-A" ? "101" : curRoom == "ADMIN-A" ? "admin" : "hall";
                    int won = 0;
                    for (Foe& f : foes) if (f.st != FoeState::Dead && npcs[f.npc].room == grp) { f.hp = 0; foeSet(f, npcs[f.npc], FoeState::Dead, "death"); won++; }
                    if (bay && bossUp(boss)) for (Npc& n : npcs) if (n.name == "boss") {
                        boss.burns = std::max(boss.burns, 2); boss.wallDone = boss.tankDone = true; boss.hp = 0;
                        bossSet(boss, n, boss.risen ? BossState::Dead : BossState::Down, "death"); won++;
                    }
                    hero.hp = tune::cHp; wantAttack = false;
                    bagMsg = won ? "Fight skipped" : "Nobody to skip here"; bagT = 2;
                }
                if (ks[SDL_SCANCODE_RETURN] || ks[SDL_SCANCODE_3]) continue;
            }
            if(event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE){ audio.play("ui_pick", 1, 0, true); menuGo(menu, Screen::Pause); continue; }
            if(kDebug && event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_BACKQUOTE){ debugKeys = !debugKeys; printf("debug keys: %s\n", debugKeys ? "on" : "off"); }
            if(event.type == SDL_KEYDOWN && !debugKeys && event.key.keysym.sym < 128 && std::string("dmtyzhbcenvp0123456789[]-=,.;'").find((char)event.key.keysym.sym) != std::string::npos) continue;//too close to the real keys
            //debug keys
            if(event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_d){ showDepth = !showDepth; printf("depth view: %s\n", showDepth ? "on" : "off"); }
            if(event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_m){ showMarkers = !showMarkers; printf("markers: %s\n", showMarkers ? "on" : "off"); }
            if(event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_t){ showTriangle = !showTriangle; printf("triangle: %s\n", showTriangle ? "on" : "off"); }
            //character keys
            if(event.type == SDL_KEYDOWN){
                SDL_Keycode k = event.key.keysym.sym;
                bool dlgKey = storyBlocks(story) && (k == SDLK_f || k == SDLK_RETURN || k == SDLK_SPACE);
                if(dlgKey && !event.key.repeat) storyAdvance(story);
                if(k == SDLK_y && !story.active && !story.scenes.empty()){
                    static size_t yi = 0;
                    auto sit = story.scenes.begin();
                    std::advance(sit, yi++ % story.scenes.size());
                    printf("scene: %s\n", sit->first.c_str());
                    startScene(story, sit->first);
                }
                if(k == SDLK_x && !npcEdit && !dlgKey) hero.wantShove = true;
                if(k == SDLK_f && lockedDoor && !story.active) startScene(story, cardLevel > 0 ? "card_low" : "need_card");
                if(k == SDLK_f && !dlgKey && !hero.dead && doorPending < 0 && curRoom.rfind("FIREBAY", 0) == 0) {
                    switch (bossUse(boss, story, player)) {
                    case BossUse::Heal: boss.healTaken = bag.bay = true; bag.herbs++; bagMsg = "Herb taken"; bagT = 2; break;
                    case BossUse::Ammo: boss.ammoTaken = bag.ammo = true; gun.spare += 8; bagMsg = "Ammo taken"; bagT = 2; break;
                    case BossUse::Gen:
                        if (bossUp(boss)) startScene(story, "gen_not_yet");
                        else { story.flags["genOn"] = 1; startScene(story, "generator_on"); }
                        break;
                    case BossUse::Exit:
                        if (mustKill()) { audio.play("denied", 0.8f); printf("exit locked, boss is alive\n"); break; }//he would come after him
                        if (boss.power < bossTune::powerUp) { startScene(story, flagOf(story, "genOn") ? "exit_charging" : "exit_dead"); break; }
                        ended = true;
                        startScene(story, "ending_alone");
                        doorDir = doorsRoot + "/exit"; doorFrames = 0;
                        while (std::filesystem::exists(doorFile(doorFrames + 1))) doorFrames++;
                        doorPending = 0; doorTime = 0; doorFrame = -1;
                        break;
                    case BossUse::None: break;
                    }
                }
                if(k == SDLK_f && !dlgKey && !hero.dead && doorPending < 0 && curRoom.rfind("102", 0) == 0 && nearHerb(bag, player)) {
                    bag.hall = true; bag.herbs++; bagMsg = "Herb taken"; bagT = 2;
                    loadRoom(pic(curRoom));
                }
                if(k == SDLK_q && !npcEdit && !storyBlocks(story) && doorPending < 0 && !fighterBusy(hero) && useHerb(bag, hero)) { bagMsg = "Herb used"; bagT = 2; }
                if(k == SDLK_f && amb.nearPc && doorPending < 0 && !dlgKey) pcOpen(amb, story);
                if(k == SDLK_f && nearDoor >= 0 && amb.step == 1) amb.t = 99;//he reaches for the door and it opens first
                else if(k == SDLK_f && nearDoor >= 0 && std::string(doors[nearDoor].toRoom) == "101-A" && !flagOf(story, "orderlyDead")) {
                    if (!story.active && !foes.empty() && foes[0].st != FoeState::Dead) startScene(story, "ward_not_yet");//would lead her to the cop
                }
                else if(k == SDLK_f && nearDoor >= 0 && std::string(doors[nearDoor].from) == "firebay" && (mustKill() || (flagOf(story, "genOn") && boss.power < bossTune::powerUp))) { if (!story.active) startScene(story, "back_not_yet"); }
                else if(k == SDLK_f && nearDoor >= 0 && std::string(doors[nearDoor].toRoom) == "ADMIN-A" && !flagOf(story, "adminHint")) { if (!story.active) startScene(story, "admin_not_yet"); }
                else if(k == SDLK_f && nearDoor >= 0 && std::string(doors[nearDoor].toRoom) == "FIREBAY-B" && !flagOf(story, "hasGun")) { if (!story.active) startScene(story, "firebay_not_yet"); }
                else if(k == SDLK_f && nearDoor >= 0 && doorPending < 0 && !dlgKey){
                    const Door& fd = doors[nearDoor];
                    if (!std::filesystem::exists(dir + "/" + fd.toRoom + "_camera.json")) {
                        printf("%s isnt built yet\n", fd.toRoom);
                    } else {
                        doorDir = doorsRoot + "/" + doorAnim[nearDoor];
                        doorFrames = 0;
                        while (std::filesystem::exists(doorFile(doorFrames + 1))) doorFrames++;
                        printf("door animation: %d frames\n", doorFrames);
                        doorPending = nearDoor; doorTime = 0; doorFrame = -1;
                        SDL_SetWindowTitle(window, "Camisado");
                    }
                }
                if(k == SDLK_4 && !bayCams.empty()){ if (!layers.packs.count("FIREBAY-A")) loadRoom("FIREBAY-A"); switchRoom("FIREBAY-B", mapWorld("firebay.png", -1.0f, -1.0f), 0.8f, 2.5f); entryX = 0.8f; entryY = 2.5f; }
                if(k == SDLK_z && !npcEdit && curRoom.rfind("FIREBAY", 0) == 0){//debug, breaks the next thing, then puts it all back
                    static const char* st[] = { "genOn", "pipe1", "pipe2", "pipe3", "pipe4", "cratesA", "cratesB" };
                    static int si = 0;
                    if (si < 7) { story.flags[st[si]] = 1; printf("on: %s\n", st[si]); si++; }
                    else { for (const char* f : st) story.flags[f] = 0; si = 0; printf("fire bay back to normal\n"); }
                }
                if(k == SDLK_5){ story.flags["lockdownSeen"] = story.flags["orderlyDead"] = story.flags["adminHint"] = story.flags["hasGun"] = 1; story.flags["cardLevel"] = 2; printf("debug: gun, card 2, story skipped to the fire bay\n"); }
                if(k == SDLK_g && !gun.loading && flagOf(story, "hasGun")){ held = 1 - held; bagT = 0; printf("holding: %s\n", held ? "pistol" : "knife"); }
                if(k == SDLK_h){ hero.hp = hero.hp > weakHp ? weakHp : 100.0f; printf("hp %.0f\n", hero.hp); }//debug, flips him between hurt and fine
                if(k == SDLK_r){ if (runClip) { runOn = !runOn; printf("run: %s\n", runOn ? "on" : "off"); } else printf("no run clip in chad.glb\n"); }
                if(k == SDLK_1){ forcedClip = 1; printf("clip: idle\n"); }
                if(k == SDLK_2){ forcedClip = 2; printf("clip: walk\n"); }
                if(k == SDLK_0){ forcedClip = 0; printf("clip: auto (walk when moving)\n"); }
                if(k == SDLK_b){ bindPose = !bindPose; printf("bind pose: %s\n", bindPose ? "on" : "off"); }
                if(k == SDLK_c){ cullMode = (cullMode == MTL::CullModeNone) ? MTL::CullModeBack : MTL::CullModeNone; printf("cull: %s\n", cullMode == MTL::CullModeNone ? "none" : "back"); }
                if(k == SDLK_LEFTBRACKET){ timeScale = std::max(0.0f, timeScale - 0.25f); printf("time scale %.2f\n", timeScale); }
                if(k == SDLK_RIGHTBRACKET){ timeScale += 0.25f; printf("time scale %.2f\n", timeScale); }
                if(k == SDLK_MINUS){ footBias = std::max(0.0f, footBias - 0.01f); printf("foot bias %.2f m\n", footBias); }
                if(k == SDLK_COMMA){ charScale = std::max(0.5f, charScale - 0.05f); printf("char scale %.2f\n", charScale); }
                if(k == SDLK_PERIOD){ charScale += 0.05f; printf("char scale %.2f\n", charScale); }
                if(k == SDLK_SEMICOLON){ charLight = std::max(0.1f, charLight - 0.1f); printf("char light %.1f\n", charLight); }
                if(k == SDLK_QUOTE){ charLight += 0.1f; printf("char light %.1f\n", charLight); }
                if(k == SDLK_EQUALS){ footBias += 0.01f; printf("foot bias %.2f m\n", footBias); }
                if(k == SDLK_p){ printf(" Char X: %f,Char Y: %f \n", charPos.x, charPos.y); }
                if(k == SDLK_p){ for (const Npc& n : npcs) printf(" npc %s room %s x %.2f y %.2f zOff %.2f yaw %.3f scale %.2f\n", n.name.c_str(), n.room.c_str(), n.x, n.y, n.zOff, n.yaw, n.scale); }
                if(k == SDLK_e){ npcEdit = !npcEdit; printf("npc edit: %s\n", npcEdit ? "on" : "off"); }
                if(k == SDLK_n && !npcs.empty()){ npcSel = (npcSel + 1) % npcs.size(); printf("npc selected: %s\n", npcs[npcSel].name.c_str()); }
                if(k == SDLK_v && haveChar){
                    static size_t wi = 0;
                    std::vector<const Clip*> ws;
                    for (const Clip& cl : ch.clips) { std::string nm = cl.name; for (char& q : nm) q = (char)std::tolower((unsigned char)q); if (nm.find("walk") != std::string::npos) ws.push_back(&cl); }
                    if (!ws.empty()) { wi = (wi + 1) % ws.size(); walkClip = ws[wi]; printf("walk clip: %s\n", walkClip->name.c_str()); }
                }
                if(k == SDLK_RETURN && !dlgKey){ if (hero.dead) { if (hero.deadFor > 2.0f) retryRoom(); } else wantAttack = true; }
                if(k == SDLK_9){ switchRoom("102_A", mapWorld("hall.png", -1.0f, -1.0f), 2.0f, 3.0f); }
                if(k == SDLK_8){ switchRoom("101-A", mapWorld("101.png", -1.0f, -1.0f), 2.2f, 3.3f); }
                if(k == SDLK_7){ switchRoom("ADMIN-A", mapWorld("admin.png", -1.0f, -1.0f), 1.5f, 2.8f); }
                if(k == SDLK_6){ switchRoom("102_B", mapWorld("hall.png", -1.0f, -1.0f), 1.5f, 8.0f); }//far end of the hall
            }
            if(event.type == SDL_KEYDOWN){
                int dx = 0, dy = 0;
                if(event.key.keysym.sym == SDLK_LEFT)  dx = -20;
                if(event.key.keysym.sym == SDLK_RIGHT) dx =  20;
                if(event.key.keysym.sym == SDLK_UP)    dy = -20;
                if(event.key.keysym.sym == SDLK_DOWN)  dy =  20;
                if((dx || dy) && debugKeys){
                    markerPx[0][0] = std::clamp(markerPx[0][0] + dx, 0, cam.width  - 1);
                    markerPx[0][1] = std::clamp(markerPx[0][1] + dy, 0, cam.height - 1);
                    placeMarkers();
                    float dep = depth[(size_t)markerPx[0][1] * cam.width + markerPx[0][0]];
                    printf("marker px(%d,%d) depth %.3f m\n", markerPx[0][0], markerPx[0][1], dep);
                }
            }
            if(event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED){
                SDL_Metal_GetDrawableSize(window, &pw, &ph);
                metalLayer->setDrawableSize(CGSizeMake(pw,ph));
                printf("pw = %d ph = %d \n", pw, ph);
                depthTex->release();
                td = MTL::TextureDescriptor::texture2DDescriptor(MTL::PixelFormatDepth32Float, pw, ph, false);
                td->setUsage(MTL::TextureUsageRenderTarget);
                td->setStorageMode(MTL::StorageModePrivate);
                depthTex = device->newTexture(td);
                makeMsaaTargets();
            }
        }

    }
    dispatch_semaphore_wait(frameSem, DISPATCH_TIME_FOREVER);
    dispatch_semaphore_wait(frameSem, DISPATCH_TIME_FOREVER);
    dispatch_semaphore_wait(frameSem, DISPATCH_TIME_FOREVER);
    dispatch_semaphore_signal(frameSem);
    dispatch_semaphore_signal(frameSem);
    dispatch_semaphore_signal(frameSem);
    //releases
    vbuf->release();
    ibuf->release();
    colorTex->release();
    depthImgTex->release();
    if (doorTex) doorTex->release();
    blackTex->release();
    dssBg->release();
    dssPrefill->release();
    if (haveChar) releaseCharacterGPU(chGpu);
    for (Npc& n : npcs) npcRelease(n);
    if (copActor.ok) releaseCharacterGPU(copActor.gpu);
    if (zombieActor.ok) releaseCharacterGPU(zombieActor.gpu);
    for (Actor* a : { &adminActor, &policeActor, &yakuActor, &bossActor }) if (a->ok) releaseCharacterGPU(a->gpu);
    if (knifeGfx.ok) releaseCharacterGPU(knifeGfx.gpu);
    if (gunGfx.ok) releaseCharacterGPU(gunGfx.gpu);
    if (flashGfx.ok) releaseCharacterGPU(flashGfx.gpu);
    if (msaaColorTex) msaaColorTex->release();
    releaseText(txt);
    menuRelease(menuGfx);
    audio.close();
    bgPSO->release();
    bgDepthPSO->release();
    cubePSO->release();
    dss->release();
    depthTex->release();
    pd->release();
    vs->release();
    fs->release();
    library->release();
    pso->release();
    queue->release();
    device->release();
    SDL_Metal_DestroyView(view);
    SDL_DestroyWindow(window);          //garbage collection
    dispatch_release(frameSem);
    SDL_Quit();
    return 0;


}