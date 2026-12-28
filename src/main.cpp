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
#include "stb_image.h"
#include "character.hpp"
#include "char_gpu.hpp"
#include "game.hpp"
#include "room101.hpp"
#include "walkgrid.hpp"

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
    SDL_Window* window = SDL_CreateWindow("Tofu", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, SCREEN_WIDTH, SCREEN_HEIGHT, SDL_WINDOW_METAL| SDL_WINDOW_ALLOW_HIGHDPI| SDL_WINDOW_RESIZABLE);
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
    const std::string dir = TOFU_EXPORTS_DIR;//path from cmake
    ///lambda
    // RoomCamera cam;
   
    RoomCamera cam;
    std::vector<float> depth;
    MTL::Texture* colorTex = nullptr;
    MTL::Texture* depthImgTex = nullptr;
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
            depth = loadDepth(dir + "/" + cam.depthFile, cam.width, cam.height);//checks file size too
        } catch (const std::exception& ex) {
            printf("depth load failed: %s\n", ex.what());
            stbi_image_free(pixels);
            return false;
        }
        //plain RGBA8Unorm so no srgb thingie, png bytes just pass thru
        colorTex = makeUploadTexture(device, MTL::PixelFormatRGBA8Unorm, iw, ih, pixels, (size_t)iw * 4);
        stbi_image_free(pixels);
        depthImgTex = makeUploadTexture(device, MTL::PixelFormatR32Float, cam.width, cam.height,
                                        depth.data(), (size_t)cam.width * sizeof(float));
        return true;
    };//lambda end
    if (!loadRoom("101-A")) return -1;
    // {
    //     float fz0 = estimateFloorZ(cam, depth);
    //     Grid g = buildGrid(cam, depth, fz0, Box{-1.0f, -1.0f, 6.0f, 5.0f});
    //     writeMap("101.png", g, classify(g));
    //     printf("wrote 101.png, %d x %d cells\n", g.w, g.h);
    // }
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
        const std::string assetDir = TOFU_ASSETS_DIR;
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
    const Clip* idleClip = haveChar ? findClip(ch, "idle") : nullptr;
    const Clip* walkClip = haveChar ? findClip(ch, "walk") : nullptr;
    if (haveChar && !idleClip && !ch.clips.empty()) idleClip = &ch.clips[0];
    if (!walkClip) walkClip = idleClip;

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
        w.map = loadMap(std::string(TOFU_MAPS_DIR) + "/" + file, x0, y0);
        return w;
    };
    World world = mapWorld("101.png", -1.0f, -1.0f);
    std::string curRoom = "101-A";
    struct HallCam { const char* name; RoomCamera cam; };
    std::vector<HallCam> hallCams;
    for (const char* n : { "102_A", "102_B", "102_C" })
        if (std::filesystem::exists(dir + "/" + n + "_camera.json")) hallCams.push_back({ n, parseCamera(dir + "/" + n + "_camera.json") });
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
        {"hall",  1.2f,  13.4f, 2.4f, 13.95f, "",       "",          0.0f, 0.0f,  0},//exit, ending goes here later
    };
    int cardLevel = 1;//doctor gives 1, the pc makes it 2. set 0 to test the lock
    //F at a door plays its animation, then switches room
    const std::string doorsRoot = TOFU_DOORS_DIR;
    const char* doorAnim[] = { "ward", "ward", "admin", "office", "exit" };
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
    auto switchRoom = [&](const std::string& name, const World& w, float sx, float sy) {
        if (!loadRoom(name)) return;//keep old room if load fails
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
    float charScale = 1.10f;//room is bigger than real life, comma and period change it
    float charLight = 1.0f;//; and ' change it
    int frameNo = 0;
    Uint64 lastTick = SDL_GetPerformanceCounter();
    bool showDepth = false;//key D
    bool showMarkers = true;//key M
    bool showTriangle = false;//key T

    bool running = true; //a flag that controls the loop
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
            if (doorTime >= animLen) {
                doorPending = -1;
                if (doorTex) { doorTex->release(); doorTex = nullptr; }
                switchRoom(dd.toRoom, mapWorld(dd.toMap, -1.0f, -1.0f), dd.sx, dd.sy);
                nearDoor = -1;
            }
        }
        bool moving = false;
                {
            const Uint8* ks = SDL_GetKeyboardState(nullptr);
            Input in{ (float)(ks[SDL_SCANCODE_J] - ks[SDL_SCANCODE_L]), (float)(ks[SDL_SCANCODE_I] - ks[SDL_SCANCODE_K]) };
            if (doorPending < 0) updatePlayer(world, player, in, dt);
            //hall cameras, leave one when he gets near the frame edge, take a bigger one that sees him well
            int hc = -1;
            for (int i = 0; i < (int)hallCams.size(); i++) if (curRoom == hallCams[i].name) hc = i;
            if (hc >= 0) {
                float hgt = 2.0f * charScale, curH = 0;
                float curS = camScore(hallCams[hc].cam, player.x, player.y, charPos.z, hgt, curH);
                int pick = -1; float pickH = 0;
                for (int i = 0; i < (int)hallCams.size(); i++) {
                    if (i == hc) continue;
                    float h = 0, sc = camScore(hallCams[i].cam, player.x, player.y, charPos.z, hgt, h);
                    bool want = curS < 30.0f ? sc >= 30.0f : (sc >= 100.0f && h > curH * 1.3f);
                    if (want && h > pickH) { pick = i; pickH = h; }
                }
                if (pick >= 0) switchRoom(hallCams[pick].name, mapWorld("hall.png", -1.0f, -1.0f), player.x, player.y);
            }
            {
                static bool wasInDoor = false;
                bool inDoor = false;
                const std::string grp = curRoom == "101-A" ? "101" : (curRoom == "ADMIN-A" ? "admin" : "hall");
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
                        if (!wasInDoor) printf("locked, needs card level %d\n", d.need);
                        break;
                    }
                    nearDoor = (int)(&d - doors);
                    break;
                }
                wasInDoor = inDoor;
                static int lastNear = -2;
                if (nearDoor != lastNear) {
                    SDL_SetWindowTitle(window, nearDoor >= 0 ? "Tofu    [F] open door" : "Tofu");
                    lastNear = nearDoor;
                }
            }
            moving = in.move != 0 && doorPending < 0;
            charPos.x = player.x; charPos.y = player.y;
            charYaw = player.yaw + 1.5707963f;//model front is -y, game forward is +x at yaw 0, hence .: a quarter turn
        }
        //open the pool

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
            enc->setViewport(MTL::Viewport{ (pw - vw) * 0.5, (ph - vh) * 0.5, vw, vh, 0.0, 1.0 });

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
                const Clip* cur = bindPose ? nullptr
                                : forcedClip == 1 ? idleClip
                                : forcedClip == 2 ? walkClip
                                : (moving ? walkClip : idleClip);
                animTime += dt * timeScale;
                evaluatePose(ch.skeleton, cur, animTime, palette);
                int slot = frameNo % 3;
                uploadPalette(chGpu, slot, palette);
                CharFrame cf;
                cf.viewProj = P * V;
                simd::float4x4 sc = matrix_identity_float4x4;
                sc.columns[0].x = sc.columns[1].y = sc.columns[2].z = charScale;
                cf.model = translate(charPos) * rotateZ(charYaw) * sc * gltfToWorld();
                cf.lightDir = simd::float4{ -0.3f, -0.4f, -0.85f, charLight };//w is brightness
                enc->setDepthStencilState(dss);
                drawCharacter(enc, chGpu, ch, cf, slot, cullMode);
            }
            frameNo++;

      
            if (showTriangle) {
                enc->setRenderPipelineState(pso);
                enc->setDepthStencilState(dss);
                enc->drawPrimitives(MTL::PrimitiveTypeTriangle, NS::UInteger(0), NS::UInteger(3));
            }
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
            if(event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE) running = false;
            //debug keys
            if(event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_d){ showDepth = !showDepth; printf("depth view: %s\n", showDepth ? "on" : "off"); }
            if(event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_m){ showMarkers = !showMarkers; printf("markers: %s\n", showMarkers ? "on" : "off"); }
            if(event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_t){ showTriangle = !showTriangle; printf("triangle: %s\n", showTriangle ? "on" : "off"); }
            //character keys
            if(event.type == SDL_KEYDOWN){
                SDL_Keycode k = event.key.keysym.sym;
                if(k == SDLK_f && nearDoor >= 0 && doorPending < 0){
                    const Door& fd = doors[nearDoor];
                    if (!std::filesystem::exists(dir + "/" + fd.toRoom + "_camera.json")) {
                        printf("%s isnt built yet\n", fd.toRoom);
                    } else {
                        doorDir = doorsRoot + "/" + doorAnim[nearDoor];
                        doorFrames = 0;
                        while (std::filesystem::exists(doorFile(doorFrames + 1))) doorFrames++;
                        printf("door animation: %d frames\n", doorFrames);
                        doorPending = nearDoor; doorTime = 0; doorFrame = -1;
                        SDL_SetWindowTitle(window, "Tofu");
                    }
                }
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
                if(dx || dy){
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
    if (msaaColorTex) msaaColorTex->release();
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