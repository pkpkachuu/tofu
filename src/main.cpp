#include <SDL.h>
#include <stdexcept>
#include <string>
#include <SDL_metal.h>
#include <Foundation/Foundation.hpp>
#include <Metal/Metal.hpp>
#include <QuartzCore/QuartzCore.hpp>
#include <cstdio>
#include <cmath>
constexpr int SCREEN_WIDTH = 1920;
constexpr int SCREEN_HEIGHT = 1080;
int main(int argc, char* argv[]){
    //runtime error thingie
    if(SDL_Init(SDL_INIT_VIDEO) < 0){
        throw std::runtime_error(std::string("SDL_Init failed!! why?: ")+SDL_GetError());
    }
    //creating window using sdl2
    //basically a pointer that points to a variable of sdl_window type thingie
    SDL_Window* window = SDL_CreateWindow("Tofu", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, SCREEN_WIDTH, SCREEN_HEIGHT, SDL_WINDOW_METAL| SDL_WINDOW_ALLOW_HIGHDPI| SDL_WINDOW_RESIZABLE |SDL_WINDOW_BORDERLESS);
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
    metalLayer->setPixelFormat(MTL::PixelFormatBGRA8Unorm);
    int pw = 0, ph = 0;
    SDL_Metal_GetDrawableSize(window, &pw, &ph);
    metalLayer->setDrawableSize(CGSizeMake(pw,ph));
    printf("pw = %d ph = %d \n", pw, ph);
    
    
    bool running = true; //a flag that controls the loop
    SDL_Event event;//tracks whatever happened
    while(running){//each pass is one frame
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
            colorAttachment->setClearColor(MTL::ClearColor(red, green, blue, 1.0));
            MTL::CommandBuffer* cb = queue->commandBuffer();
            MTL::RenderCommandEncoder* enc = cb->renderCommandEncoder(pass);
            enc->endEncoding();
            cb->presentDrawable(drawable);
            cb->commit();
        }
        pool->release();
        while(SDL_PollEvent(&event)){ //& passes the reference, checks whether anything happened since last time, returns true if yes
            if(event.type == SDL_QUIT) running = false;
            if(event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE) running = false;
            if(event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED){
                SDL_Metal_GetDrawableSize(window, &pw, &ph);
                metalLayer->setDrawableSize(CGSizeMake(pw,ph));
                printf("pw = %d ph = %d \n", pw, ph);
            }
        }

    }
    queue->release();
    device->release();
    SDL_Metal_DestroyView(view);
    SDL_DestroyWindow(window);          //garbage collection
    SDL_Quit();
    return 0;


}
