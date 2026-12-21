cmake_minimum_required(VERSION 3.20)
project(tofu LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(SDL2 REQUIRED)

add_executable(tofu src/main.cpp src/metal_impl.cpp)

target_include_directories(tofu PRIVATE third_party/metal-cpp)

target_link_libraries(tofu PRIVATE
    SDL2::SDL2
    "-framework Foundation"
    "-framework QuartzCore"
    "-framework Metal"
)