#include <SDL.h>
#include <stdexcept>
#include <string>

constexpr int SCREEN_WIDTH = 1920;
constexpr int SCREEN_HEIGHT = 1080;
int main(int argc, char* argv[]){
    //runtime error thingie 
    if(SDL_Init(SDL_INIT_VIDEO) < 0){
    throw std::runtime_error(std::string("STL_Init failed!! why?: ")+SDL_GetError());
    }
    //creating window using sdl2
    //basically a pointer that points to a variable of sdl_window type thingie
    SDL_Window* window = SDL_CreateWindow("Tofu", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, SCREEN_WIDTH, SCREEN_HEIGHT, SDL_WINDOW_METAL| SDL_WINDOW_ALLOW_HIGHDPI );
    if(window == nullptr){
        throw std::runtime_error(std::string("SDL_CreateWindow failed: ") + SDL_GetError());
    }
    bool running = true; //a flag that controls the loop
    SDL_Event event;//tracks whatever happened
    while(running){//each pass is one frame
        while(SDL_PollEvent(&event)){ //& passes the reference, checks whether anything happened since last time, returns true if yes
            if(event.type == SDL_QUIT) running = false;
            if(event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE) running = false;
 
        }

    }


    SDL_DestroyWindow(window);          //garbage collection
    SDL_Quit();
    return 0;


}