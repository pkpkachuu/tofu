cmake_minimum_required(VERSION 3.20)
project(tofu LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(SDL2 REQUIRED)
find_package(nlohmann_json REQUIRED)

add_executable(tofu src/main.cpp src/metal_impl.cpp src/stb_impl.cpp src/cgltf_impl.cpp)

target_include_directories(tofu PRIVATE third_party/metal-cpp third_party src)

#exe reads the blender exports and the glb straight from the repo for now
target_compile_definitions(tofu PRIVATE
    TOFU_EXPORTS_DIR="${CMAKE_SOURCE_DIR}/exports"
    TOFU_ASSETS_DIR="${CMAKE_SOURCE_DIR}/assets"
    TOFU_MAPS_DIR="${CMAKE_SOURCE_DIR}/maps")

target_link_libraries(tofu PRIVATE
    SDL2::SDL2
    nlohmann_json::nlohmann_json
    "-framework Foundation"
    "-framework QuartzCore"
    "-framework Metal"
)

add_custom_command(
  OUTPUT ${CMAKE_BINARY_DIR}/triangle.air
  COMMAND xcrun -sdk macosx metal -c ${CMAKE_SOURCE_DIR}/shaders/triangle.metal -o ${CMAKE_BINARY_DIR}/triangle.air
  DEPENDS ${CMAKE_SOURCE_DIR}/shaders/triangle.metal)
add_custom_command(
  OUTPUT ${CMAKE_BINARY_DIR}/shaders.metallib
  COMMAND xcrun -sdk macosx metallib ${CMAKE_BINARY_DIR}/triangle.air -o ${CMAKE_BINARY_DIR}/shaders.metallib
  DEPENDS ${CMAKE_BINARY_DIR}/triangle.air)
add_custom_target(shaders DEPENDS ${CMAKE_BINARY_DIR}/shaders.metallib)
add_dependencies(tofu shaders)

#math tests, no window no gpu
add_executable(math_test tests/math_test.cpp)
target_include_directories(math_test PRIVATE src)
#collision test
add_executable(game_test tests/game_test.cpp)
target_include_directories(game_test PRIVATE src)
#character tests (loader, skeleton, anim), also no window no gpu
add_executable(char_test tests/char_test.cpp src/cgltf_impl.cpp src/stb_impl.cpp)
target_include_directories(char_test PRIVATE src third_party tests/data)
target_compile_definitions(char_test PRIVATE TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data")
