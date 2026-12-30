#pragma once
#include <SDL.h>
#include <string>
#include <filesystem>

//inside the app the files sit next to the shaders, otherwise use the repo ones
inline std::string resDir(const char* name, const char* repo) {
    static const std::string base = [] { char* b = SDL_GetBasePath(); std::string s = b ? b : ""; SDL_free(b); return s; }();
    const std::string p = base + name;
    return std::filesystem::is_directory(p) ? p : std::string(repo);
}
