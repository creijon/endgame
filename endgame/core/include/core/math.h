// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// Minimal vector, matrix and quaternion types. Matrices are column-major like glm: m[column][row], and a
// column is what the VU1 program loads as one qword.
//
// On the EE the matrix products run on VU0 in macro mode, which is why Vec4 and Mat4 are 16-byte
// aligned: lqc2 and sqc2 move a whole qword. Those routines are derived from math3d in the ps2sdk,
//   https://github.com/ps2dev/ps2sdk/blob/master/ee/math3d/src/math3d.c
//   (c) 2005 Naomi Peori <naomi@peori.ca>, licensed under the Academic Free License version 2.0.
// math3d holds row-major matrices and multiplies row vectors; the same qword arithmetic on a
// column-major matrix and a column vector is the same product, so its instruction sequences are
// kept with the operands renamed. Two deliberate differences: the vector transform uses the
// vector's own w where math3d assumes 1, and the terms accumulate in x, y, z, w order so the
// result matches the scalar code term for term. Builds that are not for the EE, and the host
// tests, use the scalar code; tests/ee_math.cpp checks that the two agree on the EE.

#pragma once

#include <cmath>

namespace eg {

struct Vec3
{
    float x, y, z;
};

// THE WORLD'S AXES ([t107]): right-handed with z up.
// x: right
// y: forward
// z: up
// This was chosen because the primary movement in most games is on the horizontal plane and by 
// representing this in the XY components you can simplify a lot of the AI and collision math.
inline constexpr Vec3 WORLD_RIGHT{1.0f, 0.0f, 0.0f};
inline constexpr Vec3 WORLD_AHEAD{0.0f, 1.0f, 0.0f}; // ahead of that viewer; a model's front is -y
inline constexpr Vec3 WORLD_UP{0.0f, 0.0f, 1.0f};

struct alignas(16) Vec4
{
    float x, y, z, w;
};

// The Vec3 helpers stay scalar: Vec3 is three unaligned floats, used a few times per frame by
// lookAt, and moving one through VU0 costs more than the arithmetic it saves.
inline Vec3 operator+(
    const Vec3 &a,
    const Vec3 &b)
{
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
inline Vec3 operator-(
    const Vec3 &a,
    const Vec3 &b)
{
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
inline Vec3 operator*(
    const Vec3 &v,
    float scale)
{
    return {v.x * scale, v.y * scale, v.z * scale};
}
inline float dot(
    const Vec3 &a,
    const Vec3 &b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
inline Vec3 cross(
    const Vec3 &a,
    const Vec3 &b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline Vec3 normalize(const Vec3 &v)
{
    const float len = std::sqrt(dot(v, v));
    return {v.x / len, v.y / len, v.z / len};
}

struct alignas(16) Mat4
{
    float m[4][4]; // m[column][row]

    static Mat4 identity()
    {
        Mat4 r{};
        r.m[0][0] = r.m[1][1] = r.m[2][2] = r.m[3][3] = 1.0f;
        return r;
    }

    const float *column(int c) const { return m[c]; }

    // VU0 on the EE, scalar elsewhere; see the namespaces below.
    Vec4 operator*(const Vec4 &v) const;
    Mat4 operator*(const Mat4 &b) const;
};

static_assert(
    sizeof(Vec4) == 16 && alignof(Vec4) == 16,
    "Vec4 must be one aligned qword");
static_assert(
    sizeof(Mat4) == 64 && alignof(Mat4) == 16,
    "Mat4 must be four aligned qwords");

// Plain C++: what every build that is not for the EE uses, and the reference the EE test compares
// VU0 against.
namespace scalar {

inline Vec4 transform(
    const Mat4 &a,
    const Vec4 &v)
{
    return {
        a.m[0][0] * v.x + a.m[1][0] * v.y + a.m[2][0] * v.z + a.m[3][0] * v.w,
        a.m[0][1] * v.x + a.m[1][1] * v.y + a.m[2][1] * v.z + a.m[3][1] * v.w,
        a.m[0][2] * v.x + a.m[1][2] * v.y + a.m[2][2] * v.z + a.m[3][2] * v.w,
        a.m[0][3] * v.x + a.m[1][3] * v.y + a.m[2][3] * v.z + a.m[3][3] * v.w,
    };
}

inline Mat4 multiply(
    const Mat4 &a,
    const Mat4 &b)
{
    Mat4 r{};
    for (int c = 0; c < 4; ++c)
        for (int row = 0; row < 4; ++row)
            r.m[c][row] =
                a.m[0][row] * b.m[c][0] + a.m[1][row] * b.m[c][1] + a.m[2][row] * b.m[c][2] + a.m[3][row] * b.m[c][3];
    return r;
}

} // namespace scalar

#ifdef _EE
// VU0 macro mode, from math3d (see the top of the file). vf0 is the constant (0, 0, 0, 1) and is
// not used; the sequences only touch vf1 to vf8 and the accumulator, which the compiler never
// allocates, and the "memory" clobber covers the result written through the pointer.
namespace vu0 {

// a * v: the columns of a scaled by the components of v and summed. math3d's vector_apply, with
// v.w in place of the constant 1 and the terms in x, y, z, w order.
inline Vec4 transform(
    const Mat4 &a,
    const Vec4 &v)
{
    Vec4 r;
    // clang-format off
    __asm__ __volatile__(
        "lqc2         $vf1, 0x00(%1)\n"
        "lqc2         $vf2, 0x10(%1)\n"
        "lqc2         $vf3, 0x20(%1)\n"
        "lqc2         $vf4, 0x30(%1)\n"
        "lqc2         $vf5, 0x00(%2)\n"
        "vmulax.xyzw  $ACC, $vf1, $vf5\n"
        "vmadday.xyzw $ACC, $vf2, $vf5\n"
        "vmaddaz.xyzw $ACC, $vf3, $vf5\n"
        "vmaddw.xyzw  $vf6, $vf4, $vf5\n"
        "sqc2         $vf6, 0x00(%0)\n"
        :
        : "r"(&r), "r"(&a.m[0][0]), "r"(&v)
        : "memory");
    // clang-format on
    return r;
}

// a * b: column c of the result is a applied to column c of b. math3d's matrix_multiply, which
// puts one operand's qwords in vf1 to vf4 and transforms each by the other's in vf5 to vf8; for
// column-major storage that is b in vf1 to vf4 and a in vf5 to vf8.
inline Mat4 multiply(
    const Mat4 &a,
    const Mat4 &b)
{
    Mat4 r;
    // clang-format off
    __asm__ __volatile__(
        "lqc2         $vf1, 0x00(%1)\n"
        "lqc2         $vf2, 0x10(%1)\n"
        "lqc2         $vf3, 0x20(%1)\n"
        "lqc2         $vf4, 0x30(%1)\n"
        "lqc2         $vf5, 0x00(%2)\n"
        "lqc2         $vf6, 0x10(%2)\n"
        "lqc2         $vf7, 0x20(%2)\n"
        "lqc2         $vf8, 0x30(%2)\n"
        "vmulax.xyzw  $ACC, $vf5, $vf1\n"
        "vmadday.xyzw $ACC, $vf6, $vf1\n"
        "vmaddaz.xyzw $ACC, $vf7, $vf1\n"
        "vmaddw.xyzw  $vf1, $vf8, $vf1\n"
        "vmulax.xyzw  $ACC, $vf5, $vf2\n"
        "vmadday.xyzw $ACC, $vf6, $vf2\n"
        "vmaddaz.xyzw $ACC, $vf7, $vf2\n"
        "vmaddw.xyzw  $vf2, $vf8, $vf2\n"
        "vmulax.xyzw  $ACC, $vf5, $vf3\n"
        "vmadday.xyzw $ACC, $vf6, $vf3\n"
        "vmaddaz.xyzw $ACC, $vf7, $vf3\n"
        "vmaddw.xyzw  $vf3, $vf8, $vf3\n"
        "vmulax.xyzw  $ACC, $vf5, $vf4\n"
        "vmadday.xyzw $ACC, $vf6, $vf4\n"
        "vmaddaz.xyzw $ACC, $vf7, $vf4\n"
        "vmaddw.xyzw  $vf4, $vf8, $vf4\n"
        "sqc2         $vf1, 0x00(%0)\n"
        "sqc2         $vf2, 0x10(%0)\n"
        "sqc2         $vf3, 0x20(%0)\n"
        "sqc2         $vf4, 0x30(%0)\n"
        :
        : "r"(&r.m[0][0]), "r"(&b.m[0][0]), "r"(&a.m[0][0])
        : "memory");
    // clang-format on
    return r;
}

} // namespace vu0
#endif

inline Vec4 Mat4::operator*(const Vec4 &v) const
{
#ifdef _EE
    return vu0::transform(*this, v);
#else
    return scalar::transform(*this, v);
#endif
}

inline Mat4 Mat4::operator*(const Mat4 &b) const
{
#ifdef _EE
    return vu0::multiply(*this, b);
#else
    return scalar::multiply(*this, b);
#endif
}

// OpenGL-style perspective: camera looks down -z, clip w = -z_view, z_ndc in [-1, 1].
inline Mat4 perspective(
    float fovyRadians,
    float aspect,
    float near,
    float far)
{
    const float f = 1.0f / std::tan(fovyRadians * 0.5f);
    Mat4 r{};
    r.m[0][0] = f / aspect;
    r.m[1][1] = f;
    r.m[2][2] = (far + near) / (near - far);
    r.m[3][2] = 2.0f * far * near / (near - far);
    r.m[2][3] = -1.0f;
    return r;
}

// Right-handed look-at, as glm::lookAt.
inline Mat4 lookAt(
    const Vec3 &eye,
    const Vec3 &target,
    const Vec3 &up)
{
    const Vec3 f = normalize(target - eye);
    const Vec3 s = normalize(cross(f, up));
    const Vec3 u = cross(s, f);
    Mat4 r = Mat4::identity();
    // clang-format off
    r.m[0][0] = s.x; r.m[1][0] = s.y; r.m[2][0] = s.z;
    r.m[0][1] = u.x; r.m[1][1] = u.y; r.m[2][1] = u.z;
    r.m[0][2] = -f.x; r.m[1][2] = -f.y; r.m[2][2] = -f.z;
    // clang-format on
    r.m[3][0] = -dot(s, eye);
    r.m[3][1] = -dot(u, eye);
    r.m[3][2] = dot(f, eye);
    return r;
}

// Clip space to GS primitive space, applied before the divide by w so it folds into one matrix:
//   x' = (width/2) x + 2048 w          pixels, centred on the 2048 origin that XYOFFSET removes
//   y' = -(height/2) y + 2048 w        NDC y points up, GS y points down
//   z' = (zMax/2) w - (zMax/2) z       near plane maps to zMax, far plane to 0: bigger Z is nearer,
//                                      which is what ZTST GEQUAL with a Z buffer cleared to 0 wants
inline Mat4 gsViewport(
    float width,
    float height,
    float zMax)
{
    Mat4 r{};
    r.m[0][0] = width * 0.5f;
    r.m[3][0] = 2048.0f;
    r.m[1][1] = -height * 0.5f;
    r.m[3][1] = 2048.0f;
    r.m[2][2] = -zMax * 0.5f;
    r.m[3][2] = zMax * 0.5f;
    r.m[3][3] = 1.0f;
    return r;
}

// A rotation as a unit quaternion: (x, y, z) is the axis times the sine of half the angle, w the
// cosine. One aligned qword. The arithmetic is scalar; VU0 versions can follow as the matrix ones
// did, when something does enough of it to matter.
struct alignas(16) Quat
{
    float x, y, z, w;

    static Quat identity() { return {0.0f, 0.0f, 0.0f, 1.0f}; }

    // The rotation by an angle in radians about a unit axis, right-handed.
    static Quat axisAngle(
        const Vec3 &axis,
        float radians)
    {
        const float s = std::sin(radians * 0.5f);
        return {axis.x * s, axis.y * s, axis.z * s, std::cos(radians * 0.5f)};
    }
};

static_assert(
    sizeof(Quat) == 16 && alignof(Quat) == 16,
    "Quat must be one aligned qword");

// The rotation b followed by the rotation a, as with matrices.
inline Quat operator*(
    const Quat &a,
    const Quat &b)
{
    return {
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
    };
}

// The opposite rotation, for a unit quaternion.
inline Quat conjugate(const Quat &q) { return {-q.x, -q.y, -q.z, q.w}; }

// Back to unit length, which products drift from.
inline Quat normalize(const Quat &q)
{
    const float scale = 1.0f / std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return {q.x * scale, q.y * scale, q.z * scale, q.w * scale};
}

// v turned by q.
inline Vec3 rotate(
    const Quat &q,
    const Vec3 &v)
{
    const Vec3 axis{q.x, q.y, q.z};
    return v + cross(axis, cross(axis, v) + v * q.w) * 2.0f;
}

// The rotation as a matrix: quatToMat3() from Spock's splat.vert, which is column-major as Mat4
// is, with the fourth row and column the identity's. About half the work of rotating the three
// axes with rotate(): 48 EE instructions against 92 at -O2 (counted, not timed).
inline Mat4 rotation(const Quat &q)
{
    Mat4 r = Mat4::identity();
    r.m[0][0] = 1.0f - 2.0f * q.y * q.y - 2.0f * q.z * q.z;
    r.m[0][1] = 2.0f * q.x * q.y + 2.0f * q.w * q.z;
    r.m[0][2] = 2.0f * q.x * q.z - 2.0f * q.w * q.y;
    r.m[1][0] = 2.0f * q.x * q.y - 2.0f * q.w * q.z;
    r.m[1][1] = 1.0f - 2.0f * q.x * q.x - 2.0f * q.z * q.z;
    r.m[1][2] = 2.0f * q.y * q.z + 2.0f * q.w * q.x;
    r.m[2][0] = 2.0f * q.x * q.z + 2.0f * q.w * q.y;
    r.m[2][1] = 2.0f * q.y * q.z - 2.0f * q.w * q.x;
    r.m[2][2] = 1.0f - 2.0f * q.x * q.x - 2.0f * q.y * q.y;
    return r;
}

} // namespace eg
