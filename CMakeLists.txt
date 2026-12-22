
cmake_minimum_required(VERSION 3.20)
project(tofu LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(SDL2 REQUIRED)

add_executable(tofu src/main.cpp src/metal_impl.cpp)
add_executable(math_test tests/math_test.cpp)
target_include_directories(math_test PRIVATE src)

target_include_directories(tofu PRIVATE third_party/metal-cpp)

target_link_libraries(tofu PRIVATE
    SDL2::SDL2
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