#pragma once
#include <simd/simd.h>
#include <nlohmann/json.hpp>
#include <fstream>
#include <vector>
#include <string>
#include <stdexcept>
#include <cmath>
#include "core/math.hpp"
#include "packed.hpp"

struct RoomCamera {
    int width = 0, height = 0;
    simd::float4x4 cameraToWorld;//from blenders matrix_world
    simd::float4x4 view;//world -> camera
    float fovYRad = 0.0f;
    float nearZ = 0.1f, farZ = 100.0f;
    std::string colorFile, depthFile;
};

inline simd::float4x4 matFromRowMajor(const nlohmann::json& rows) {
    simd::float4x4 m = matrix_identity_float4x4;
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
            m.columns[c][r] = rows[r][c].get<float>();
    return m;
}

inline RoomCamera parseCamera(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("cannot open camera file: " + path);
    nlohmann::json j = nlohmann::json::parse(in);

    RoomCamera c;
    c.width  = j.at("resolution").at(0).get<int>();
    c.height = j.at("resolution").at(1).get<int>();
    c.cameraToWorld = matFromRowMajor(j.at("camera_to_world"));
    c.view = inverseRigid(c.cameraToWorld);

    simd::float4x4 fromFile = matFromRowMajor(j.at("world_to_camera"));
    float err = 0.0f;
    for (int col = 0; col < 4; col++)
        for (int row = 0; row < 4; row++)
            err = std::fmax(err, std::fabs(c.view.columns[col][row] - fromFile.columns[col][row]));
    if (err > 1e-4f)
        throw std::runtime_error("camera matrix mismatch (our inverse vs world_to_camera), max diff " + std::to_string(err));

    c.fovYRad = j.at("fov_y_rad").get<float>();
    c.nearZ   = j.at("clip_start").get<float>();
    c.farZ    = j.at("clip_end").get<float>();
    c.colorFile = j.at("color_file").get<std::string>();
    c.depthFile = j.at("depth_file").get<std::string>();
    return c;
}

//raw float32, top row first, size must match
inline std::vector<float> loadDepth(const std::string& path, int w, int h) {
    if (path.size() > 4 && path.compare(path.size() - 4, 4, ".png") == 0) {//the small ones in the app
        std::vector<float> p;
        if (!loadPackedDepth(path, w, h, p)) throw std::runtime_error("cannot open depth file: " + path);
        return p;
    }
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) throw std::runtime_error("cannot open depth file: " + path);
    size_t bytes = (size_t)in.tellg();
    size_t want  = (size_t)w * (size_t)h * sizeof(float);
    if (bytes != want)
        throw std::runtime_error("depth file size mismatch: got " + std::to_string(bytes) +
                                 " bytes, expected " + std::to_string(want));
    std::vector<float> d((size_t)w * (size_t)h);
    in.seekg(0);
    in.read(reinterpret_cast<char*>(d.data()), (std::streamsize)bytes);
    return d;
}

inline float focalPx(const RoomCamera& c) {
    return (c.height * 0.5f) / std::tan(c.fovYRad * 0.5f);
}

inline simd::float3 unprojectPixel(const RoomCamera& c, float px, float py, float depth) {
    float f  = focalPx(c);
    float xn = (px + 0.5f - c.width  * 0.5f) / f;
    float yn = -(py + 0.5f - c.height * 0.5f) / f;
    simd::float4 pc{ xn * depth, yn * depth, -depth, 1.0f };//camera looks down -Z
    simd::float4 w = c.cameraToWorld * pc;
    return simd::float3{ w.x, w.y, w.z };
}

//world point -> pixel
inline simd::float2 projectToPixel(const RoomCamera& c, simd::float3 world) {
    simd::float4 pc = c.view * simd::float4{ world.x, world.y, world.z, 1.0f };
    float d = -pc.z;
    float f = focalPx(c);
    return simd::float2{ f * pc.x / d + c.width * 0.5f - 0.5f,
                        -f * pc.y / d + c.height * 0.5f - 0.5f };
}
