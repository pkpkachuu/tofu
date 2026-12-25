#pragma once
#include <simd/simd.h>
#include <vector>
#include <string>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <stdexcept>
#include <algorithm>
#include "cgltf.h"
#include "stb_image.h"

//one interleaved vertex, cpu and gpu agree on every byte
struct SkinnedVertex {
    float pos[3];//offset 0
    float nrm[3];//offset 12
    float uv[2];//offset 24
    uint8_t joints[4];//offset 32, indexes into the palette
    float weights[4];//offset 36, floats cuz unorm8 weights dont always sum to 1
};
static_assert(sizeof(SkinnedVertex) == 52, "vertex layout drifted");

struct Trs { float t[3]; float r[4]; float s[3]; };//r is x,y,z,w

struct Skeleton {
    std::vector<int> parent;//parent joint or -1, always smaller than the child
    std::vector<Trs> restPose;
    std::vector<simd::float4x4> inverseBind;
    std::vector<simd::float4x4> rootBase;//world matrix of the non joint node above a root joint, identity otherwise
    std::vector<std::string> names;
    simd::float4x4 bindMatrix = matrix_identity_float4x4;//mesh node world matrix, palette at rest == this (identity for most files)
};

struct Channel { int joint; int path; bool step; std::vector<float> times; std::vector<float> values; };
struct Clip { std::string name; float duration = 0; std::vector<Channel> channels; };
struct ImageData { int w = 0, h = 0; std::vector<uint8_t> rgba; };
struct SubMesh { uint32_t indexStart; uint32_t indexCount; int texture; };

struct CharacterAsset {
    std::vector<SkinnedVertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<SubMesh> subMeshes;
    std::vector<ImageData> textures;
    Skeleton skeleton;
    std::vector<Clip> clips;
    int weightViolations = 0;//vertices whose weights didnt sum to 1 (fixed at load)
    int jointViolations = 0;//vertices pointing at a joint that doesnt exist
    float minY = 0, maxY = 0;
};

inline simd::float4x4 trsToMatrix(const Trs& x) {
    float qx = x.r[0], qy = x.r[1], qz = x.r[2], qw = x.r[3];
    float r[3][3] = {
        { 1 - 2*(qy*qy + qz*qz), 2*(qx*qy - qz*qw),     2*(qx*qz + qy*qw) },
        { 2*(qx*qy + qz*qw),     1 - 2*(qx*qx + qz*qz), 2*(qy*qz - qx*qw) },
        { 2*(qx*qz - qy*qw),     2*(qy*qz + qx*qw),     1 - 2*(qx*qx + qy*qy) } };
    simd::float4x4 m = matrix_identity_float4x4;
    for (int c = 0; c < 3; c++)
        m.columns[c] = simd::float4{ r[0][c] * x.s[c], r[1][c] * x.s[c], r[2][c] * x.s[c], 0 };//T*R*S, scale hits the columns
    m.columns[3] = simd::float4{ x.t[0], x.t[1], x.t[2], 1 };
    return m;
}

inline void slerp4(const float* a, const float* b, float u, float* out) {
    float bb[4] = { b[0], b[1], b[2], b[3] };
    float d = a[0]*bb[0] + a[1]*bb[1] + a[2]*bb[2] + a[3]*bb[3];
    if (d < 0) { for (float& v : bb) v = -v; d = -d; }//hemisphere fix, otherwise it spins the long way round
    float k0, k1;
    if (d > 0.9995f) { k0 = 1 - u; k1 = u; }//almost same rotation, plain lerp is fine
    else {
        float th = std::acos(d), sn = std::sin(th);
        k0 = std::sin((1 - u) * th) / sn;
        k1 = std::sin(u * th) / sn;
    }
    float len = 0;
    for (int i = 0; i < 4; i++) { out[i] = k0 * a[i] + k1 * bb[i]; len += out[i] * out[i]; }
    len = std::sqrt(len);
    for (int i = 0; i < 4; i++) out[i] /= len;
}

//sampling
inline void sampleChannel(const Channel& c, float t, Trs& out) {
    int n = (int)c.times.size();
    if (n == 0) return;
    int comps = (c.path == 1) ? 4 : 3;
    int k = 0;
    float u = 0;
    if (t >= c.times[n - 1]) k = n - 1;
    else if (t > c.times[0]) {
        k = (int)(std::upper_bound(c.times.begin(), c.times.end(), t) - c.times.begin()) - 1;//last key <= t
        u = (t - c.times[k]) / (c.times[k + 1] - c.times[k]);
    }
    const float* a = &c.values[(size_t)k * comps];
    const float* b = (k + 1 < n) ? &c.values[(size_t)(k + 1) * comps] : a;
    if (c.step) { b = a; u = 0; }
    float res[4];
    if (c.path == 1) slerp4(a, b, u, res);
    else for (int i = 0; i < 3; i++) res[i] = a[i] + (b[i] - a[i]) * u;
    if (c.path == 0) for (int i = 0; i < 3; i++) out.t[i] = res[i];
    else if (c.path == 1) for (int i = 0; i < 4; i++) out.r[i] = res[i];
    else for (int i = 0; i < 3; i++) out.s[i] = res[i];
}

inline void evaluatePose(const Skeleton& sk, const Clip* clip, float t, std::vector<simd::float4x4>& palette) {
    size_t n = sk.parent.size();
    std::vector<Trs> local = sk.restPose;
    if (clip) {
        float tt = t;
        if (clip->duration > 0) { tt = std::fmod(t, clip->duration); if (tt < 0) tt += clip->duration; }//loop
        for (const Channel& c : clip->channels) sampleChannel(c, tt, local[c.joint]);
    }
    std::vector<simd::float4x4> global(n);
    palette.resize(n);
    for (size_t j = 0; j < n; j++) {
        simd::float4x4 L = trsToMatrix(local[j]);
        global[j] = (sk.parent[j] < 0) ? sk.rootBase[j] * L : global[sk.parent[j]] * L;
        palette[j] = global[j] * sk.inverseBind[j];
    }
}

inline const Clip* findClip(const CharacterAsset& a, const char* part) {
    std::string p = part;
    for (char& ch : p) ch = (char)std::tolower((unsigned char)ch);
    for (const Clip& c : a.clips) {
        std::string nm = c.name;
        for (char& ch : nm) ch = (char)std::tolower((unsigned char)ch);
        if (nm.find(p) != std::string::npos) return &c;
    }
    return nullptr;
}

//loading
inline simd::float4x4 mat16(const float* m) {//gltf is column major, same as simd
    simd::float4x4 r;
    for (int c = 0; c < 4; c++) r.columns[c] = simd::float4{ m[c*4], m[c*4+1], m[c*4+2], m[c*4+3] };
    return r;
}

inline bool decodeImage(const cgltf_image* img, const std::string& dir, ImageData& out) {
    int w = 0, h = 0, ch = 0;
    stbi_uc* px = nullptr;
    if (img->buffer_view) {
        const uint8_t* p = (const uint8_t*)img->buffer_view->buffer->data + img->buffer_view->offset;
        px = stbi_load_from_memory(p, (int)img->buffer_view->size, &w, &h, &ch, 4);
    } else if (img->uri && std::strncmp(img->uri, "data:", 5) != 0) {
        std::string u = img->uri;
        cgltf_decode_uri(&u[0]);
        u.resize(std::strlen(u.c_str()));
        px = stbi_load((dir + "/" + u).c_str(), &w, &h, &ch, 4);
    }
    if (!px) return false;
    out.w = w; out.h = h;
    out.rgba.assign(px, px + (size_t)w * h * 4);
    stbi_image_free(px);
    return true;
}

inline CharacterAsset loadCharacter(const std::string& path) {
    cgltf_options opt = {};
    cgltf_data* data = nullptr;
    if (cgltf_parse_file(&opt, path.c_str(), &data) != cgltf_result_success)
        throw std::runtime_error("cant parse " + path);
    struct Guard { cgltf_data* d; ~Guard() { cgltf_free(d); } } guard{ data };
    if (cgltf_load_buffers(&opt, data, path.c_str()) != cgltf_result_success)
        throw std::runtime_error("cant load buffers of " + path);
    if (cgltf_validate(data) != cgltf_result_success) printf("warning: cgltf_validate complained about %s\n", path.c_str());
    std::string dir = path.substr(0, path.find_last_of('/') == std::string::npos ? 0 : path.find_last_of('/'));

    CharacterAsset out;
    auto nodeIdx = [&](const cgltf_node* n) { return (int)(n - data->nodes); };

    //which skin, which mesh nodes use it
    const cgltf_skin* skin = nullptr;
    for (size_t i = 0; i < data->nodes_count && !skin; i++)
        if (data->nodes[i].mesh && data->nodes[i].skin) skin = data->nodes[i].skin;
    std::vector<const cgltf_node*> meshNodes;
    for (size_t i = 0; i < data->nodes_count; i++) {
        const cgltf_node* n = &data->nodes[i];
        if (!n->mesh) continue;
        if (skin ? (n->skin == skin) : true) meshNodes.push_back(n);
    }
    if (meshNodes.empty()) throw std::runtime_error("no mesh in " + path);

    //skeleton
    Skeleton& sk = out.skeleton;
    std::vector<int> oldToNew;//old = index in skin.joints, new = sorted so parents come first
    std::vector<int> nodeToOld(data->nodes_count, -1);
    if (skin) {
        size_t nj = skin->joints_count;
        if (nj > 255) throw std::runtime_error("more than 255 joints, vertex joints are 1 byte");
        for (size_t i = 0; i < nj; i++) nodeToOld[nodeIdx(skin->joints[i])] = (int)i;
        std::vector<int> oldParent(nj), depth(nj, 0);
        for (size_t i = 0; i < nj; i++) {
            const cgltf_node* p = skin->joints[i]->parent;
            oldParent[i] = p ? nodeToOld[nodeIdx(p)] : -1;
            if (oldParent[i] < 0) {//parent isnt a joint, make sure no joint hides further up
                for (const cgltf_node* a = p; a; a = a->parent)
                    if (nodeToOld[nodeIdx(a)] >= 0) throw std::runtime_error("non joint node between two joints, not supported");
            }
        }
        for (size_t i = 0; i < nj; i++)
            for (int p = oldParent[i]; p >= 0; p = oldParent[p]) depth[i]++;
        std::vector<int> order(nj);
        for (size_t i = 0; i < nj; i++) order[i] = (int)i;
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return depth[a] < depth[b]; });
        oldToNew.assign(nj, 0);
        for (size_t k = 0; k < nj; k++) oldToNew[order[k]] = (int)k;
        sk.parent.resize(nj); sk.restPose.resize(nj); sk.inverseBind.resize(nj); sk.rootBase.resize(nj); sk.names.resize(nj);
        for (size_t k = 0; k < nj; k++) {
            int o = order[k];
            const cgltf_node* n = skin->joints[o];
            if (n->has_matrix) throw std::runtime_error("joint uses a matrix transform, export with TRS");
            Trs x = { {0, 0, 0}, {0, 0, 0, 1}, {1, 1, 1} };
            if (n->has_translation) std::memcpy(x.t, n->translation, sizeof(x.t));
            if (n->has_rotation) std::memcpy(x.r, n->rotation, sizeof(x.r));
            if (n->has_scale) std::memcpy(x.s, n->scale, sizeof(x.s));
            sk.restPose[k] = x;
            sk.parent[k] = oldParent[o] >= 0 ? oldToNew[oldParent[o]] : -1;
            sk.names[k] = n->name ? n->name : "joint";
            sk.inverseBind[k] = matrix_identity_float4x4;
            if (skin->inverse_bind_matrices) {
                float m[16];
                cgltf_accessor_read_float(skin->inverse_bind_matrices, (cgltf_size)o, m, 16);
                sk.inverseBind[k] = mat16(m);
            }
            sk.rootBase[k] = matrix_identity_float4x4;
            if (sk.parent[k] < 0 && n->parent) {//armature node and friends above the root bone
                float m[16];
                cgltf_node_transform_world(n->parent, m);
                sk.rootBase[k] = mat16(m);
            }
        }
        float m[16];
        cgltf_node_transform_world(meshNodes[0], m);
        sk.bindMatrix = mat16(m);
    } else {//static mesh: one identity joint, node transforms get baked into the vertices below
        sk.parent = { -1 }; sk.restPose = { Trs{ {0,0,0}, {0,0,0,1}, {1,1,1} } };
        sk.inverseBind = { matrix_identity_float4x4 }; sk.rootBase = { matrix_identity_float4x4 }; sk.names = { "static" };
    }
    int jointCount = (int)sk.parent.size();

    //meshes
    std::vector<const cgltf_image*> seenImages;
    auto textureFor = [&](const cgltf_material* mat) -> int {
        const cgltf_image* img = nullptr;
        if (mat && mat->has_pbr_metallic_roughness && mat->pbr_metallic_roughness.base_color_texture.texture)
            img = mat->pbr_metallic_roughness.base_color_texture.texture->image;
        if (img) {
            for (size_t i = 0; i < seenImages.size(); i++) if (seenImages[i] == img) return (int)i;
            ImageData d;
            if (decodeImage(img, dir, d)) { seenImages.push_back(img); out.textures.push_back(std::move(d)); return (int)out.textures.size() - 1; }
            printf("warning: couldnt decode an image in %s, using flat colour\n", path.c_str());
        }
        ImageData d; d.w = d.h = 1;//flat colour fallback, base colour factor or white
        float f[4] = { 1, 1, 1, 1 };
        if (mat && mat->has_pbr_metallic_roughness) std::memcpy(f, mat->pbr_metallic_roughness.base_color_factor, sizeof(f));
        for (int i = 0; i < 4; i++) d.rgba.push_back((uint8_t)std::lround(std::clamp(f[i], 0.0f, 1.0f) * 255.0f));
        seenImages.push_back(nullptr);
        out.textures.push_back(std::move(d));
        return (int)out.textures.size() - 1;
    };

    out.minY = 1e30f; out.maxY = -1e30f;
    for (const cgltf_node* mn : meshNodes) {
        float wm[16];
        cgltf_node_transform_world(mn, wm);
        simd::float4x4 W = mat16(wm);
        for (size_t pi = 0; pi < mn->mesh->primitives_count; pi++) {
            const cgltf_primitive& prim = mn->mesh->primitives[pi];
            if (prim.type != cgltf_primitive_type_triangles) continue;
            const cgltf_accessor *aPos = nullptr, *aNrm = nullptr, *aUv = nullptr, *aJ = nullptr, *aW = nullptr;
            for (size_t ai = 0; ai < prim.attributes_count; ai++) {
                const cgltf_attribute& at = prim.attributes[ai];
                if (at.type == cgltf_attribute_type_position) aPos = at.data;
                else if (at.type == cgltf_attribute_type_normal) aNrm = at.data;
                else if (at.type == cgltf_attribute_type_texcoord && at.index == 0) aUv = at.data;
                else if (at.type == cgltf_attribute_type_joints && at.index == 0) aJ = at.data;
                else if (at.type == cgltf_attribute_type_weights && at.index == 0) aW = at.data;
            }
            if (!aPos) continue;
            size_t vc = aPos->count;
            uint32_t base = (uint32_t)out.vertices.size();
            for (size_t v = 0; v < vc; v++) {
                SkinnedVertex sv = {};
                cgltf_accessor_read_float(aPos, v, sv.pos, 3);
                if (aNrm) cgltf_accessor_read_float(aNrm, v, sv.nrm, 3); else { sv.nrm[1] = 1; }
                if (aUv) cgltf_accessor_read_float(aUv, v, sv.uv, 2);
                if (skin && aJ && aW) {
                    cgltf_uint j[4] = {0, 0, 0, 0};
                    cgltf_accessor_read_uint(aJ, v, j, 4);
                    cgltf_accessor_read_float(aW, v, sv.weights, 4);
                    float sum = sv.weights[0] + sv.weights[1] + sv.weights[2] + sv.weights[3];
                    for (int i = 0; i < 4; i++) {
                        if (j[i] >= (cgltf_uint)jointCount) { out.jointViolations++; sv.joints[i] = 0; sv.weights[i] = 0; }
                        else sv.joints[i] = (uint8_t)oldToNew[j[i]];//remap to the sorted order
                    }
                    sum = sv.weights[0] + sv.weights[1] + sv.weights[2] + sv.weights[3];
                    if (sum < 1e-6f) { sv.weights[0] = 1; sum = 1; }
                    if (std::fabs(sum - 1.0f) > 0.01f) out.weightViolations++;
                    for (float& w : sv.weights) w /= sum;//renormalise
                } else {
                    sv.weights[0] = 1;//joint 0, weight 1
                    if (!skin) {//bake node transform
                        simd::float4 p = W * simd::float4{ sv.pos[0], sv.pos[1], sv.pos[2], 1 };
                        simd::float4 n = W * simd::float4{ sv.nrm[0], sv.nrm[1], sv.nrm[2], 0 };
                        sv.pos[0] = p.x; sv.pos[1] = p.y; sv.pos[2] = p.z;
                        sv.nrm[0] = n.x; sv.nrm[1] = n.y; sv.nrm[2] = n.z;
                    }
                }
                out.minY = std::min(out.minY, sv.pos[1]); out.maxY = std::max(out.maxY, sv.pos[1]);
                out.vertices.push_back(sv);
            }
            SubMesh sm;
            sm.indexStart = (uint32_t)out.indices.size();
            size_t ic = prim.indices ? prim.indices->count : vc;
            for (size_t i = 0; i < ic; i++) out.indices.push_back(base + (uint32_t)(prim.indices ? cgltf_accessor_read_index(prim.indices, i) : i));
            sm.indexCount = (uint32_t)ic;
            sm.texture = textureFor(prim.material);
            out.subMeshes.push_back(sm);
        }
    }
    if (out.vertices.empty()) throw std::runtime_error("no triangles in " + path);

    //animations
    if (skin) {
        for (size_t ai = 0; ai < data->animations_count; ai++) {
            const cgltf_animation& an = data->animations[ai];
            Clip clip;
            clip.name = an.name ? an.name : ("clip" + std::to_string(ai));
            for (size_t ci = 0; ci < an.channels_count; ci++) {
                const cgltf_animation_channel& ch = an.channels[ci];
                if (!ch.target_node) continue;
                int o = nodeToOld[nodeIdx(ch.target_node)];
                if (o < 0) continue;//animates something that isnt a joint (armature node etc)
                int path;
                if (ch.target_path == cgltf_animation_path_type_translation) path = 0;
                else if (ch.target_path == cgltf_animation_path_type_rotation) path = 1;
                else if (ch.target_path == cgltf_animation_path_type_scale) path = 2;
                else continue;
                if (ch.sampler->interpolation == cgltf_interpolation_type_cubic_spline)
                    throw std::runtime_error("cubic spline animation in " + clip.name + ", not supported yet");
                Channel c;
                c.joint = oldToNew[o]; c.path = path; c.step = ch.sampler->interpolation == cgltf_interpolation_type_step;
                c.times.resize(cgltf_accessor_unpack_floats(ch.sampler->input, nullptr, 0));
                cgltf_accessor_unpack_floats(ch.sampler->input, c.times.data(), c.times.size());
                c.values.resize(cgltf_accessor_unpack_floats(ch.sampler->output, nullptr, 0));
                cgltf_accessor_unpack_floats(ch.sampler->output, c.values.data(), c.values.size());
                if (!c.times.empty()) clip.duration = std::max(clip.duration, c.times.back());
                clip.channels.push_back(std::move(c));
            }
            out.clips.push_back(std::move(clip));
        }
    }
    return out;
}
