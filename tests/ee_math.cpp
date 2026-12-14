// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// EE-side check that the VU0 macro-mode matrix routines in math.h agree with the scalar ones.
// Build with make test-ee, boot build/endgame/tests/ee_math.elf on PCSX2 or a console, and read the
// console: the last line is "ee_math: N checks, M failures". It also prints COP0 Count ticks per
// product and per transform for both paths.

#include "endgame/math.h"

#include <kernel.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>

using namespace endgame;

namespace {

int g_checks = 0;
int g_failures = 0;

void check(
    bool ok,
    const char *what)
{
    ++g_checks;
    if (!ok)
    {
        ++g_failures;
        std::printf("ee_math: FAIL %s\n", what);
    }
}

// Within a few ulps of each other, relative to the larger magnitude once that is above 1.
bool close(
    float a,
    float b)
{
    const float magnitude = std::fabs(a) > std::fabs(b) ? std::fabs(a) : std::fabs(b);
    return std::fabs(a - b) <= 1e-5f * (magnitude > 1.0f ? magnitude : 1.0f);
}

bool close(
    const Vec4 &a,
    const Vec4 &b)
{
    return close(a.x, b.x) && close(a.y, b.y) && close(a.z, b.z) && close(a.w, b.w);
}

bool close(
    const Mat4 &a,
    const Mat4 &b)
{
    for (int c = 0; c < 4; ++c)
        for (int row = 0; row < 4; ++row)
            if (!close(a.m[c][row], b.m[c][row]))
                return false;
    return true;
}

bool same(
    const Mat4 &a,
    const Mat4 &b)
{
    for (int c = 0; c < 4; ++c)
        for (int row = 0; row < 4; ++row)
            if (a.m[c][row] != b.m[c][row])
                return false;
    return true;
}

bool same(
    const Vec4 &a,
    const Vec4 &b)
{
    return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w;
}

// A matrix with a different, non-trivial value in every slot.
Mat4 fill(float seed)
{
    Mat4 r;
    for (int c = 0; c < 4; ++c)
        for (int row = 0; row < 4; ++row)
            r.m[c][row] = 10.0f * std::sin(seed + 4.0f * (float)c + (float)row) + (float)(c - row);
    return r;
}

float sum(const Vec4 &v) { return v.x + v.y + v.z + v.w; }

float sum(const Mat4 &a)
{
    float s = 0.0f;
    for (int c = 0; c < 4; ++c)
        for (int row = 0; row < 4; ++row)
            s += a.m[c][row];
    return s;
}

uint32_t count()
{
    uint32_t v;
    __asm__ __volatile__("mfc0 %0, $9" : "=r"(v));
    return v;
}

} // namespace

int main()
{
    std::printf("ee_math: VU0 against scalar\n");

    // What the cube does: the view-projection, a view matrix per orbit step, the product, and the
    // eight corners through it.
    const Mat4 vp = gsViewport(640, 512, 65535.0f) * perspective(1.0f, 4.0f / 3.0f, 1.0f, 20.0f);
    check(
        close(vp, scalar::multiply(gsViewport(640, 512, 65535.0f), perspective(1.0f, 4.0f / 3.0f, 1.0f, 20.0f))),
        "viewport * perspective");
    for (int i = 0; i < 24; ++i)
    {
        const float t = (float)i * 0.2618f;
        const Vec3 eye{5.0f * std::sin(t), 3.0f, 5.0f * std::cos(t)};
        const Mat4 view = lookAt(eye, Vec3{0, 0, 0}, Vec3{0, 1, 0});
        const Mat4 mvp = vp * view;
        check(close(mvp, scalar::multiply(vp, view)), "mvp product");
        for (int corner = 0; corner < 8; ++corner)
        {
            const Vec4 v{corner & 1 ? 1.0f : -1.0f, corner & 2 ? 1.0f : -1.0f, corner & 4 ? 1.0f : -1.0f, 1.0f};
            check(close(mvp * v, scalar::transform(mvp, v)), "corner transform");
        }
    }

    // General matrices, both operand orders, and vectors whose w is not 1.
    for (int i = 0; i < 16; ++i)
    {
        const Mat4 a = fill((float)i * 1.7f);
        const Mat4 b = fill((float)i * 2.3f + 0.5f);
        check(close(a * b, scalar::multiply(a, b)), "general product");
        check(close(b * a, scalar::multiply(b, a)), "general product, operands swapped");
        const Vec4 v{std::sin((float)i), std::cos((float)i), 0.5f * (float)i, 0.25f + (float)i};
        check(close(a * v, scalar::transform(a, v)), "general transform with w");
    }

    // Exact cases: a product with the identity only multiplies by 1 and adds 0.
    const Mat4 a = fill(3.0f);
    const Mat4 b = fill(7.0f);
    const Mat4 id = Mat4::identity();
    check(same(id * a, a), "identity * a is a, exactly");
    check(same(a * id, a), "a * identity is a, exactly");
    check(same(id * Vec4{1, 2, 3, 4}, Vec4{1, 2, 3, 4}), "identity * v is v, exactly");
    check(!close(a * b, scalar::multiply(b, a)), "a * b differs from b * a, so the operand order is checked");

    // Heap objects get the 16-byte alignment the loads need (over-aligned new).
    auto heap = std::make_unique<Mat4>(a);
    check(((uintptr_t)heap.get() & 15) == 0, "heap Mat4 is 16-byte aligned");
    check(same(*heap * id, a), "heap matrix product");

    // Timing. The matrix changes every iteration so the scalar product cannot be hoisted, and the
    // sink takes every element so nothing can be skipped.
    constexpr int N = 10000;
    Mat4 m = a;
    float sink = 0.0f;
    uint32_t t0 = count();
    for (int i = 0; i < N; ++i)
    {
        m.m[0][0] = (float)i;
        sink += sum(scalar::multiply(m, b));
    }
    uint32_t t1 = count();
    for (int i = 0; i < N; ++i)
    {
        m.m[0][0] = (float)i;
        sink += sum(vu0::multiply(m, b));
    }
    uint32_t t2 = count();
    for (int i = 0; i < N; ++i)
    {
        m.m[0][0] = (float)i;
        sink += sum(scalar::transform(m, Vec4{1, 2, 3, 1}));
    }
    uint32_t t3 = count();
    for (int i = 0; i < N; ++i)
    {
        m.m[0][0] = (float)i;
        sink += sum(vu0::transform(m, Vec4{1, 2, 3, 1}));
    }
    uint32_t t4 = count();
    std::printf(
        "ee_math: Count ticks per op: product scalar %u, VU0 %u; transform scalar %u, VU0 %u (sink %g)\n",
        (unsigned)((t1 - t0) / N), (unsigned)((t2 - t1) / N), (unsigned)((t3 - t2) / N), (unsigned)((t4 - t3) / N),
        (double)sink);

    std::printf("ee_math: %d checks, %d failures\n", g_checks, g_failures);
    SleepThread();
    return g_failures ? 1 : 0;
}
