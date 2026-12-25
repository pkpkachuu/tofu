#include <cstdio>
#include <cmath>
#include <vector>
#include "character.hpp"
#include "char_expected.hpp"

static int fails = 0;
static void check(bool ok, const char* what) { printf("%s %s\n", ok ? "PASS" : "FAIL", what); if (!ok) fails++; }

static float maxDiff(const simd::float4x4& a, const simd::float4x4& b) {
    float w = 0;
    for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) w = std::max(w, std::fabs(a.columns[c][r] - b.columns[c][r]));
    return w;
}

int main() {
    const std::string dir = TEST_DATA_DIR;

    {
        CharacterAsset a = loadCharacter(dir + "/test_skin.glb");
        check(a.skeleton.parent.size() == 3, "plain: 3 joints");
        check(a.vertices.size() == 72, "plain: 72 vertices");
        check(a.subMeshes.size() == 3 && a.textures.size() == 2, "plain: 3 submeshes, 2 textures");
        check(a.clips.size() == 2, "plain: idle + walk");
        check(findClip(a, "walk") != nullptr && findClip(a, "idle") != nullptr, "plain: findClip by name");
        check(a.weightViolations == 0 && a.jointViolations == 0, "plain: weights sum to 1, joints in range");
        check(std::fabs(a.minY - 0.0f) < 1e-4f && std::fabs(a.maxY - 1.8f) < 1e-4f, "plain: height is 1.8 m");
        std::vector<simd::float4x4> pal;
        evaluatePose(a.skeleton, nullptr, 0, pal);
        float worst = 0;
        for (auto& J : pal) worst = std::max(worst, maxDiff(J, matrix_identity_float4x4));
        printf("bind pose worst error %.2e\n", worst);
        check(worst < 1e-3f, "plain: palette is identity at bind pose");
    }

    {
        CharacterAsset a = loadCharacter(dir + "/test_skin_xform.glb");
        const Skeleton& sk = a.skeleton;
        bool order = sk.parent[0] == -1 && sk.parent[1] < 1 && sk.parent[2] < 2;
        check(order, "xform: parents come before children after reorder");
        check(a.weightViolations == 0 && a.jointViolations == 0, "xform: weights + joints ok");
        std::vector<simd::float4x4> pal;
        evaluatePose(sk, nullptr, 0, pal);
        float worst = 0;
        for (auto& J : pal) worst = std::max(worst, maxDiff(J, sk.bindMatrix));
        printf("bind pose worst error vs mesh matrix %.2e\n", worst);
        check(worst < 1e-3f, "xform: palette == mesh node matrix at bind pose");

        const Clip* test = findClip(a, "test");
        check(test != nullptr && std::fabs(test->duration - 1.0f) < 1e-6f, "xform: test clip, 1 s long");
        //the vertex on the top joint, moved by that joint's matrix, vs the numpy sim
        int top = -1;
        for (size_t j = 0; j < sk.names.size(); j++) if (sk.names[j] == "Top") top = (int)j;
        simd::float4 v{ kSampleVertex[0], kSampleVertex[1], kSampleVertex[2], 1 };
        struct { float t; const float* e; } cases[] = { {0.5f, kExpectedT5}, {0.99999f, kExpectedT10}, {1.5f, kExpectedT5} };//1.5 wraps to 0.5
        for (auto& cs : cases) {
            evaluatePose(sk, test, cs.t, pal);
            simd::float4 r = pal[top] * v;
            float e = std::max({ std::fabs(r.x - cs.e[0]), std::fabs(r.y - cs.e[1]), std::fabs(r.z - cs.e[2]) });
            char msg[96]; std::snprintf(msg, sizeof(msg), "xform: skinned vertex at t=%.2f matches numpy (err %.1e)", cs.t, e);
            check(e < 1e-3f, msg);
        }
    }

    {
        float a[4] = {0, 0, 0, 1}, b[4] = {0, 0, -0.7071068f, -0.7071068f}, o[4];
        slerp4(a, b, 0.5f, o);
        check(std::fabs(o[2]) < 0.4f && o[3] > 0.9f, "slerp hemisphere fix");
    }
    printf(fails ? "SOME TESTS FAILED\n" : "all good\n");
    return fails ? 1 : 0;
}
