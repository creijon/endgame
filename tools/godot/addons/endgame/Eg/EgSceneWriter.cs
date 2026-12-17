// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;

namespace Endgame.Eg;

/// <summary>
/// Writes a scene as the JSON text of a .esc file, to the schema in tickets/t005_scene.md, which
/// eg::scene::Scene::load() reads. A key at its default is left out, a node is one line, and its
/// children follow one space further in:
///
///     {
///     "prefab": {"chl": [
///      {"nme": "lamp", "typ": "drawable", "msh": "lamp", "dsp": 1}
///     ]},
///     "static": {"nme": "Yard", "chl": [
///      {"nme": "Lamp", "typ": "instance", "ref": "lamp", "pos": [1.5, 0, 0]}
///     ]}
///     }
///
/// What the loader would refuse is refused here first, with the same path to the node in the
/// message, so a file that is written loads, given the meshes it names.
/// </summary>
public static class EgSceneWriter
{
    /// <summary>The most levels a tree may have, its root counted: eg::scene::MAX_DEPTH.</summary>
    public const int MaxDepth = 32;

    private const int Mask16 = 0xFFFF;

    public static string Write(
        EgSceneFile file,
        out EgSceneInfo info)
    {
        var text = new StringBuilder();
        var prefabs = new HashSet<string>(StringComparer.Ordinal); // the prefab nodes that are complete
        text.Append('{');
        bool first = true;

        int Tree(
            string key,
            EgSceneNode root,
            bool always)
        {
            // An instance may name any prefab from the other two trees, and in the prefab tree
            // only one that has ended, which is what the set holds as that tree is written.
            if (!always && IsDefault(root))
                return 1; // a missing key is a root alone
            text.Append(first ? "\n" : ",\n");
            first = false;
            text.Append('"').Append(key).Append("\": ");
            return Node(text, root, key, 0, key == "prefab", prefabs);
        }

        int prefabNodes = Tree("prefab", file.Prefab, false);
        int staticNodes = Tree("static", file.Static, true);
        int dynamicNodes = Tree("dynamic", file.Dynamic, false);
        text.Append("\n}\n");

        string result = text.ToString();
        info = new EgSceneInfo(staticNodes, dynamicNodes, prefabNodes, prefabs.Count, Encoding.UTF8.GetByteCount(result));
        return result;
    }

    private static bool IsDefault(EgSceneNode node)
    {
        return node.Name == null && node.Type == EgSceneNodeType.Empty && node.Transform == EgSceneTransform.Identity
            && node.Dispatch == 0 && !node.Hidden && node.Children.Count == 0;
    }

    /// <summary>Writes a node and all under it. Returns how many nodes that was.</summary>
    private static int Node(
        StringBuilder text,
        EgSceneNode node,
        string where,
        int depth,
        bool inPrefabTree,
        HashSet<string> prefabs)
    {
        if (depth >= MaxDepth)
            throw new EgSceneException($"{where}: deeper than {MaxDepth} levels, which is the most a scene's tree may have");

        text.Append('{');
        bool first = true;
        StringBuilder Key(string key)
        {
            text.Append(first ? "\"" : ", \"").Append(key).Append("\": ");
            first = false;
            return text;
        }

        if (node.Name != null)
            String(Key("nme"), node.Name);

        switch (node.Type)
        {
            case EgSceneNodeType.Drawable:
                if (string.IsNullOrEmpty(node.Mesh))
                    throw new EgSceneException($"{where}: a drawable with no mesh");
                if (node.Drawable < 0 || node.Drawable > Mask16)
                    throw new EgSceneException($"{where}: the Drawable index is {node.Drawable}, and it has 16 bits");
                Key("typ").Append("\"drawable\"");
                String(Key("msh"), node.Mesh);
                if (node.Drawable != 0)
                    Key("drw").Append(node.Drawable.ToString(CultureInfo.InvariantCulture));
                break;
            case EgSceneNodeType.Instance:
                if (string.IsNullOrEmpty(node.Prefab))
                    throw new EgSceneException($"{where}: an instance of no prefab");
                if (!prefabs.Contains(node.Prefab))
                    throw new EgSceneException($"{where}: there is no prefab named \"{node.Prefab}\"{(inPrefabTree ? " that ends before this node" : "")}");
                Key("typ").Append("\"instance\"");
                String(Key("ref"), node.Prefab);
                break;
        }
        if (node.Type != EgSceneNodeType.Drawable && (node.Mesh != null || node.Drawable != 0))
            throw new EgSceneException($"{where}: only a drawable has a mesh and a Drawable index");
        if (node.Type != EgSceneNodeType.Instance && node.Prefab != null)
            throw new EgSceneException($"{where}: only an instance names a prefab");

        if (node.Dispatch < 0 || node.Dispatch > Mask16)
            throw new EgSceneException($"{where}: the dispatch mask is 0x{node.Dispatch:X}, and it has 16 bits");
        if (node.Dispatch != 0)
            Key("dsp").Append(node.Dispatch.ToString(CultureInfo.InvariantCulture));

        EgSceneTransform t = node.Transform;
        if (t.X != 0 || t.Y != 0 || t.Z != 0)
            Numbers(Key("pos"), where, t.X, t.Y, t.Z);
        if (t.Qx != 0 || t.Qy != 0 || t.Qz != 0 || t.Qw != 1)
        {
            double lengthSquared = (double)t.Qx * t.Qx + (double)t.Qy * t.Qy + (double)t.Qz * t.Qz + (double)t.Qw * t.Qw;
            if (!(Math.Abs(lengthSquared - 1.0) <= 0.001))
                throw new EgSceneException($"{where}: the rotation is not a unit quaternion");
            Numbers(Key("rot"), where, t.Qx, t.Qy, t.Qz, t.Qw);
        }
        if (!(t.Scale > 0) || !float.IsFinite(t.Scale))
            throw new EgSceneException($"{where}: the scale is {t.Scale.ToString(CultureInfo.InvariantCulture)}, and it has to be above 0");
        if (t.Scale != 1)
            Key("scl").Append(Number(t.Scale, where));

        if (node.Hidden)
            Key("flg").Append("[\"hidden\"]");

        int count = 1;
        if (node.Children.Count > 0)
        {
            Key("chl").Append('[');
            for (int i = 0; i < node.Children.Count; ++i)
            {
                EgSceneNode child = node.Children[i];
                text.Append(i == 0 ? "\n" : ",\n").Append(' ', depth + 1);
                count += Node(text, child, $"{where}/{child.Name ?? $"[{i}]"}", depth + 1, inPrefabTree, prefabs);
            }
            text.Append('\n').Append(' ', depth).Append(']');
        }
        text.Append('}');

        // As in the loader: a prefab can be named only once all of it is there, so nothing draws
        // itself, and no two can share a name.
        if (inPrefabTree && node.Name != null && !prefabs.Add(node.Name))
            throw new EgSceneException($"{where}: there are two prefab nodes named \"{node.Name}\"");
        return count;
    }

    private static void Numbers(
        StringBuilder text,
        string where,
        params float[] values)
    {
        text.Append('[');
        for (int i = 0; i < values.Length; ++i)
            text.Append(i == 0 ? "" : ", ").Append(Number(values[i], where));
        text.Append(']');
    }

    /// <summary>The shortest text that reads back as the same single-precision number.</summary>
    private static string Number(
        float value,
        string where)
    {
        if (!float.IsFinite(value))
            throw new EgSceneException($"{where}: a number that is not finite");
        if (value == 0)
            return "0"; // and not -0
        return value.ToString("R", CultureInfo.InvariantCulture);
    }

    private static void String(
        StringBuilder text,
        string value)
    {
        text.Append('"');
        foreach (char c in value)
        {
            switch (c)
            {
                case '"':
                    text.Append("\\\"");
                    break;
                case '\\':
                    text.Append("\\\\");
                    break;
                default:
                    if (c < 0x20)
                        text.Append("\\u").Append(((int)c).ToString("x4", CultureInfo.InvariantCulture));
                    else
                        text.Append(c);
                    break;
            }
        }
        text.Append('"');
    }
}
