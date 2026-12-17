// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using System;
using System.Globalization;

namespace Endgame.Eg;

/// <summary>
/// A transform as eg::Transform has it: a position, one scale and a unit quaternion (x, y, z, w).
/// A point is scaled, then turned, then moved.
/// </summary>
public readonly record struct EgSceneTransform(
    float X,
    float Y,
    float Z,
    float Scale,
    float Qx,
    float Qy,
    float Qz,
    float Qw)
{
    public static readonly EgSceneTransform Identity = new(0, 0, 0, 1, 0, 0, 0, 1);

    /// <summary>
    /// How far the three axes of a matrix may differ in length, as a fraction of the longest, and
    /// how far the cosine of the angle between two of them may be from 0. Single precision leaves
    /// a few parts in ten million after a rotation; anything a person typed is far outside this.
    /// </summary>
    public const double Tolerance = 1e-4;

    /// <summary>
    /// The transform a matrix is, when it is one: x, y and z are the matrix's columns (where the
    /// axes go) and origin its translation. Throws, naming the node as where, for a matrix that
    /// eg::Transform cannot hold: axes of different lengths, axes not at right angles, a mirror
    /// image, or no size at all.
    /// </summary>
    public static EgSceneTransform FromMatrix(
        ReadOnlySpan<double> x,
        ReadOnlySpan<double> y,
        ReadOnlySpan<double> z,
        ReadOnlySpan<double> origin,
        string where)
    {
        foreach (double value in (double[])[x[0], x[1], x[2], y[0], y[1], y[2], z[0], z[1], z[2], origin[0], origin[1], origin[2]])
        {
            if (!double.IsFinite(value))
                throw new EgSceneException($"{where}: the transform has a number that is not finite");
        }

        double sx = Length(x);
        double sy = Length(y);
        double sz = Length(z);
        double longest = Math.Max(sx, Math.Max(sy, sz));
        double shortest = Math.Min(sx, Math.Min(sy, sz));
        string scales = $"({Text(sx)}, {Text(sy)}, {Text(sz)})";
        if (shortest <= 1e-12)
            throw new EgSceneException($"{where}: the scale is {scales}; a scale of zero cannot be exported");
        if (longest - shortest > longest * Tolerance)
            throw new EgSceneException($"{where}: the scale is {scales}; endgame has one scale for all three axes, so make them the same");

        // The axes at unit length are the rotation's columns.
        double[] ux = [x[0] / sx, x[1] / sx, x[2] / sx];
        double[] uy = [y[0] / sy, y[1] / sy, y[2] / sy];
        double[] uz = [z[0] / sz, z[1] / sz, z[2] / sz];
        if (Math.Abs(Dot(ux, uy)) > Tolerance || Math.Abs(Dot(uy, uz)) > Tolerance || Math.Abs(Dot(uz, ux)) > Tolerance)
            throw new EgSceneException($"{where}: the axes are not at right angles (the transform is skewed); endgame has a rotation and one scale only");
        double handed = Dot(Cross(ux, uy), uz);
        if (handed < 0)
            throw new EgSceneException($"{where}: the transform is a mirror image (a negative scale); endgame cannot hold one, so mirror the mesh instead");

        double m00 = ux[0], m01 = uy[0], m02 = uz[0];
        double m10 = ux[1], m11 = uy[1], m12 = uz[1];
        double m20 = ux[2], m21 = uy[2], m22 = uz[2];
        double qx, qy, qz, qw;
        double trace = m00 + m11 + m22;
        if (trace > 0)
        {
            double s = Math.Sqrt(trace + 1.0) * 2.0;
            qw = 0.25 * s;
            qx = (m21 - m12) / s;
            qy = (m02 - m20) / s;
            qz = (m10 - m01) / s;
        }
        else if (m00 > m11 && m00 > m22)
        {
            double s = Math.Sqrt(1.0 + m00 - m11 - m22) * 2.0;
            qw = (m21 - m12) / s;
            qx = 0.25 * s;
            qy = (m01 + m10) / s;
            qz = (m02 + m20) / s;
        }
        else if (m11 > m22)
        {
            double s = Math.Sqrt(1.0 + m11 - m00 - m22) * 2.0;
            qw = (m02 - m20) / s;
            qx = (m01 + m10) / s;
            qy = 0.25 * s;
            qz = (m12 + m21) / s;
        }
        else
        {
            double s = Math.Sqrt(1.0 + m22 - m00 - m11) * 2.0;
            qw = (m10 - m01) / s;
            qx = (m02 + m20) / s;
            qy = (m12 + m21) / s;
            qz = 0.25 * s;
        }
        double length = Math.Sqrt(qx * qx + qy * qy + qz * qz + qw * qw);
        qx /= length;
        qy /= length;
        qz /= length;
        qw /= length;

        // Six decimal places, which is a thousandth of a millimetre at a metre's reach, so that a
        // quarter turn is written as 0.707107 and not as the noise single precision leaves; then
        // one of the two quaternions that are the same rotation, so a scene always exports alike.
        qx = Math.Round(qx, 6);
        qy = Math.Round(qy, 6);
        qz = Math.Round(qz, 6);
        qw = Math.Round(qw, 6);
        double lead = qw != 0 ? qw : qx != 0 ? qx : qy != 0 ? qy : qz;
        if (lead < 0)
        {
            qx = -qx;
            qy = -qy;
            qz = -qz;
            qw = -qw;
        }

        // The scale to six figures for the same reason: 0.5 turned comes back as 0.50000006.
        double scale = double.Parse(((sx + sy + sz) / 3.0).ToString("G6", CultureInfo.InvariantCulture), CultureInfo.InvariantCulture);
        return new EgSceneTransform(
            (float)origin[0], (float)origin[1], (float)origin[2],
            (float)scale,
            (float)(qx + 0.0), (float)(qy + 0.0), (float)(qz + 0.0), (float)(qw + 0.0)); // + 0.0: no -0
    }

    private static double Length(ReadOnlySpan<double> v)
    {
        return Math.Sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    }

    private static double Dot(
        double[] a,
        double[] b)
    {
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    }

    private static double[] Cross(
        double[] a,
        double[] b)
    {
        return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
    }

    private static string Text(double value)
    {
        return value.ToString("G6", CultureInfo.InvariantCulture);
    }
}
