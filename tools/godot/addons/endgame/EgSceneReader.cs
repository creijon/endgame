// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using Endgame.Eg;
using Endgame.Vu;
using Godot;

namespace Endgame;

/// <summary>
/// The names the exported meshes go by, which is what a drawable's "msh" holds: a mesh's name is
/// the name of the EgMeshExport resource that exports it, less the .tres, as its .ems file is.
/// </summary>
public sealed class EgMeshNames
{
    private readonly Dictionary<ulong, SortedSet<string>> m_byObject = new();
    private readonly Dictionary<string, SortedSet<string>> m_byPath = new(StringComparer.Ordinal);
    private readonly Dictionary<string, EgMeshAttributes> m_attributes = new(StringComparer.Ordinal); // by mesh name

    /// <summary>Records that the export resource at exportPath exports mesh, with those attributes.</summary>
    public void Add(
        Mesh mesh,
        string exportPath,
        EgMeshAttributes attributes)
    {
        m_attributes[Path.GetFileNameWithoutExtension(exportPath)] = attributes;
        static void Put<TKey>(
            Dictionary<TKey, SortedSet<string>> map,
            TKey key,
            string value)
            where TKey : notnull
        {
            if (!map.TryGetValue(key, out SortedSet<string>? set))
                map.Add(key, set = new SortedSet<string>(StringComparer.Ordinal));
            set.Add(value);
        }

        Put(m_byObject, mesh.GetInstanceId(), exportPath);
        if (!string.IsNullOrEmpty(mesh.ResourcePath))
            Put(m_byPath, mesh.ResourcePath, exportPath);
    }

    /// <summary>The name of a node's mesh. Throws when no resource exports it, or more than one does.</summary>
    public string Find(
        Mesh mesh,
        string where)
    {
        var exports = new SortedSet<string>(StringComparer.Ordinal);
        if (m_byObject.TryGetValue(mesh.GetInstanceId(), out SortedSet<string>? byObject))
            exports.UnionWith(byObject);
        string path = mesh.ResourcePath;
        if (!string.IsNullOrEmpty(path) && m_byPath.TryGetValue(path, out SortedSet<string>? byPath))
            exports.UnionWith(byPath);

        if (exports.Count == 1)
            return Path.GetFileNameWithoutExtension(exports.Min!);
        if (exports.Count > 1)
            throw new EgSceneException($"{where}: {path} is exported by {string.Join(" and ", exports)}, and a scene cannot say which it means; keep one");
        if (string.IsNullOrEmpty(path) || path.Contains("::"))
            throw new EgSceneException($"{where}: the mesh is kept inside the scene, where no EgMeshExport resource can name it; save it as a file of its own and make a EgMeshExport for it under {AssetExporter.AssetRoot}");
        throw new EgSceneException($"{where}: {path} has no EgMeshExport resource under {AssetExporter.AssetRoot}, which is what exports the mesh and names it; make one");
    }

    /// <summary>The vertex attributes the mesh of that name is exported with.</summary>
    public EgMeshAttributes Attributes(string name)
    {
        return m_attributes[name];
    }
}

/// <summary>
/// Reads a Godot scene into the three trees of a .esc file [t005]:
///
/// - A node is static unless it is in the Godot group "dynamic". Such a node goes to the dynamic
///   tree with all under it, as a child of that tree's root, at the place it has in the scene.
/// - A scene instanced in the scene is a prefab: it is exported once into the prefab tree, named
///   after its file, and the node that instances it becomes an instance of that. With Editable
///   Children ticked on it, its nodes are exported in place as if they were the scene's own.
/// - A MeshInstance3D is a drawable: its mesh must be one an EgMeshExport resource exports, its
///   render layers are the dispatch mask. An instanced scene is an instance. Every other node is
///   empty, and one of those that is neither a plain Node3D nor has anything under it is left out
///   (a camera or a light, say).
/// - A drawable's material is the one Godot draws it with: its Material Override, else its
///   Surface Material Override, else the mesh's own. It must be an EgMaterial, and its shader one
///   that the mesh's exported attributes are enough for.
/// - An instance whose scene's root is an EgPrefab takes that node's Material, if it has one: it
///   replaces the material of every drawable of the prefab. Of prefabs inside prefabs the
///   outermost one's counts.
/// - The materials used are written into the file, in shader order and then by name. A material
///   is named by its Resource Name, else by its file, else by its id in the scene it is kept in.
/// - A node that is not visible is hidden. Names are written unless asked not to be.
///
/// eg::Transform is a position, one scale and a rotation, so a node scaled differently along its
/// axes, skewed or mirrored stops the export with a message naming it. So do a tree deeper than
/// the loader takes, and a Node3D whose parent is not one: Godot places that in the world, not
/// under its parent.
/// </summary>
public sealed class EgSceneReader
{
    /// <summary>The Godot group that puts a node and all under it in the dynamic tree.</summary>
    public const string DynamicGroup = "dynamic";

    private enum Tree
    {
        Static,
        Dynamic,
        Prefab,
    }

    private readonly EgMeshNames m_meshes;
    private readonly bool m_names;
    private readonly Action<string> m_log;
    private readonly EgSceneFile m_file = new();
    private readonly Dictionary<string, string> m_prefabOfScene = new(StringComparer.Ordinal); // scene path to prefab name
    private readonly Dictionary<string, string> m_sceneOfPrefab = new(StringComparer.Ordinal);
    private readonly Dictionary<string, int> m_uses = new(StringComparer.Ordinal);
    private readonly HashSet<string> m_reading = new(StringComparer.Ordinal);
    private readonly SortedDictionary<string, int> m_leftOut = new(StringComparer.Ordinal);
    private readonly SortedDictionary<string, int> m_madeEmpty = new(StringComparer.Ordinal);
    private readonly Dictionary<ulong, string> m_materialNames = new(); // by the EgMaterial's instance id
    private readonly Dictionary<string, (EgMaterial Source, EgSceneMaterial Material)> m_materials = new(StringComparer.Ordinal);
    // The meshes each prefab draws, its prefabs' included, and those of the prefabs being read.
    private readonly Dictionary<string, SortedSet<string>> m_prefabMeshes = new(StringComparer.Ordinal);
    private readonly Stack<SortedSet<string>> m_drawing = new();

    private EgSceneReader(
        EgMeshNames meshes,
        bool names,
        Action<string> log)
    {
        m_meshes = meshes;
        m_names = names;
        m_log = log;
    }

    /// <summary>
    /// Reads the scene at path (res:// or absolute). meshes names the drawables' meshes; with
    /// names false only the prefabs, which the instances need, are named in the file.
    /// </summary>
    public static EgSceneFile Read(
        string path,
        EgMeshNames meshes,
        bool names,
        Action<string> log)
    {
        var reader = new EgSceneReader(meshes, names, log);
        Node root = Instantiate(path, path);
        try
        {
            EgSceneNode? converted = reader.Convert(root, root, $"{path}: {root.Name}", Transform3D.Identity, Tree.Static, true, null);
            if (converted != null)
                reader.m_file.Static = converted;
        }
        finally
        {
            root.Free();
        }

        // In shader order, so that the loader's numbers keep each shader's materials together.
        reader.m_file.Materials.AddRange(reader.m_materials.Values
            .OrderBy(m => (int)m.Source.EgShader)
            .ThenBy(m => m.Material.Name, StringComparer.Ordinal)
            .Select(m => m.Material));

        if (reader.m_uses.Count > 0)
            log($"{path}: prefabs {string.Join(", ", reader.m_file.Prefab.Children.Select(p => $"{p.Name} x{reader.m_uses[p.Name!]}"))}");
        if (reader.m_madeEmpty.Count > 0)
            log($"{path}: exported as empty nodes: {Counted(reader.m_madeEmpty)}");
        if (reader.m_leftOut.Count > 0)
            log($"{path}: left out, with nothing in them to export: {Counted(reader.m_leftOut)}");
        return reader.m_file;
    }

    private static string Counted(SortedDictionary<string, int> classes)
    {
        return string.Join(", ", classes.Select(c => $"{c.Value} {c.Key}"));
    }

    private static Node Instantiate(
        string path,
        string where)
    {
        // where is the path itself for the scene being exported, and the instancing node for a prefab.
        string what = where == path ? path : $"{where}: {path}";
        if (!ResourceLoader.Exists(path))
            throw new EgSceneException($"{what}: no such scene, or not imported yet (godot --headless --import, which make runs)");
        PackedScene? scene = ResourceLoader.Load(path) as PackedScene;
        if (scene == null)
            throw new EgSceneException($"{what}: not a scene");
        Node? root = scene.Instantiate();
        if (root == null)
            throw new EgSceneException($"{what}: a scene with no nodes");
        return root;
    }

    /// <summary>
    /// A node and all under it as a node of the file, or null if it is not to be one. top is the
    /// root of the scene the node was made from, which is the node itself when isTop; toParent
    /// takes the parent's space to that of the scene's root, for a node that leaves its parent
    /// for the dynamic tree. material is that of an EgPrefab above whose nodes are exported in
    /// place, which this node is drawn in if it is one of that prefab's.
    /// </summary>
    private EgSceneNode? Convert(
        Node node,
        Node top,
        string where,
        Transform3D toParent,
        Tree tree,
        bool isTop,
        EgMaterial? material)
    {
        Node3D? spatial = node as Node3D;
        if (spatial == null && !isTop)
        {
            // Godot gives a Node3D whose parent is not one its transform in the world, so what is
            // under a plain Node cannot be exported under that node's parent as it is.
            Node3D? inside = FirstSpatial(node);
            if (inside != null)
                throw new EgSceneException($"{where}: is a {node.GetClass()}, not a Node3D, and has the Node3D \"{inside.Name}\" under it, which Godot then places in the world and not under its parents; make this node a Node3D");
            Count(m_leftOut, node.GetClass());
            return null;
        }
        if (spatial != null && spatial.TopLevel && !isTop)
            throw new EgSceneException($"{where}: has Top Level set, so Godot places it in the world and not under its parent; untick it");

        Transform3D local = spatial?.Transform ?? Transform3D.Identity;
        Transform3D toNode = toParent * local;

        // A dynamic node leaves the tree it is in for the dynamic tree's root, keeping its place.
        bool isDynamic = node.IsInGroup(DynamicGroup);
        if (isDynamic && tree == Tree.Static)
        {
            EgSceneNode? moved = Fill(node, top, where, toNode, toNode, Tree.Dynamic, isTop, material);
            if (moved != null)
                m_file.Dynamic.Children.Add(moved);
            return null;
        }
        if (isDynamic && tree == Tree.Prefab && !isTop)
            m_log($"warning: {where} is in the group \"{DynamicGroup}\" inside a prefab, where nothing is dynamic; exported as the rest of the prefab is");

        return Fill(node, top, where, local, toNode, tree, isTop, material);
    }

    /// <summary>Convert()'s second half: the node with the transform it is to have.</summary>
    private EgSceneNode? Fill(
        Node node,
        Node top,
        string where,
        Transform3D transform,
        Transform3D toNode,
        Tree tree,
        bool isTop,
        EgMaterial? material)
    {
        var result = new EgSceneNode();
        bool isPrefabRoot = tree == Tree.Prefab && isTop;
        // In the prefab tree a name is what an instance asks for, so only the prefabs have one.
        if (m_names && tree != Tree.Prefab)
            result.Name = node.Name;
        // A prefab is placed by the node that instances it, whose transform and visibility this
        // one's are in the scene; here it is the prefab's own space.
        if (!isPrefabRoot)
        {
            result.Transform = Decompose(transform, where);
            result.Hidden = node is Node3D { Visible: false };
        }

        bool isInstance = !isTop && !string.IsNullOrEmpty(node.SceneFilePath) && !top.IsEditableInstance(node);
        // An EgPrefab's material is its instance's. As a prefab's own root it has no instance
        // here: each node that instances the scene has the material, and says so itself.
        EgPrefab? prefabRoot = isPrefabRoot ? null : node as EgPrefab;
        EgMaterial? below = material ?? prefabRoot?.Material;
        if (isInstance)
        {
            result.Type = EgSceneNodeType.Instance;
            result.Prefab = PrefabOf(node.SceneFilePath, where);
            if (below != null)
            {
                result.Material = MaterialOf(below, where);
                foreach (string mesh in m_prefabMeshes[result.Prefab])
                    CheckShader(below, result.Material, mesh, where);
            }
            foreach (SortedSet<string> drawing in m_drawing)
                drawing.UnionWith(m_prefabMeshes[result.Prefab]);
        }
        else if (node is MeshInstance3D drawable)
        {
            if (drawable.Mesh == null)
            {
                m_log($"warning: {where} has no mesh");
            }
            else
            {
                uint layers = drawable.Layers;
                if ((layers & ~0xFFFFu) != 0)
                    throw new EgSceneException($"{where}: is on a render layer above 16 (the layers are 0x{layers:X}); they become the dispatch mask, which has 16 bits");
                result.Type = EgSceneNodeType.Drawable;
                result.Mesh = m_meshes.Find(drawable.Mesh, where);
                result.Dispatch = (int)layers;
                EgMaterial drawn = material ?? ActiveMaterial(drawable, where);
                result.Material = MaterialOf(drawn, where);
                CheckShader(drawn, result.Material, result.Mesh, where);
                foreach (SortedSet<string> drawing in m_drawing)
                    drawing.Add(result.Mesh);
            }
        }

        foreach (Node child in node.GetChildren())
        {
            // An instance's nodes are the prefab's; what the scene added under it is the scene's.
            if (isInstance && child.Owner == node)
                continue;
            // An EgPrefab's material is for its own nodes, not for what a scene added under it.
            EgMaterial? given = prefabRoot != null && material == null && !prefabRoot.Owns(child) ? null : below;
            EgSceneNode? converted = Convert(child, top, $"{where}/{child.Name}", toNode, tree, false, given);
            if (converted != null)
                result.Children.Add(converted);
        }

        if (result.Type == EgSceneNodeType.Empty && !isTop && node.GetClass() != "Node3D")
        {
            if (result.Children.Count == 0)
            {
                Count(m_leftOut, node.GetClass());
                return null;
            }
            Count(m_madeEmpty, node.GetClass());
        }
        return result;
    }

    /// <summary>The name of the prefab an instanced scene is, exporting it first if this is its first use.</summary>
    private string PrefabOf(
        string scenePath,
        string where)
    {
        if (m_prefabOfScene.TryGetValue(scenePath, out string? known))
        {
            ++m_uses[known];
            return known;
        }
        if (!m_reading.Add(scenePath))
            throw new EgSceneException($"{where}: {scenePath} instances itself");

        string name = Path.GetFileNameWithoutExtension(scenePath);
        if (m_sceneOfPrefab.TryGetValue(name, out string? other))
            throw new EgSceneException($"{where}: {scenePath} and {other} would both be the prefab \"{name}\"; rename one");

        Node root = Instantiate(scenePath, where);
        var meshes = new SortedSet<string>(StringComparer.Ordinal);
        m_drawing.Push(meshes);
        try
        {
            // The prefabs it instances are exported, and so added to the tree, before it is: an
            // instance in the prefab tree can only name a prefab that ends before it.
            EgSceneNode prefab = Convert(root, root, $"{scenePath}: {root.Name}", Transform3D.Identity, Tree.Prefab, true, null)!;
            prefab.Name = name;
            m_file.Prefab.Children.Add(prefab);
        }
        finally
        {
            m_drawing.Pop();
            root.Free();
        }
        m_prefabMeshes.Add(name, meshes);

        m_reading.Remove(scenePath);
        m_prefabOfScene.Add(scenePath, name);
        m_sceneOfPrefab.Add(name, scenePath);
        m_uses.Add(name, 1);
        return name;
    }

    /// <summary>The material Godot draws a mesh instance with, which has to be an EgMaterial.</summary>
    private EgMaterial ActiveMaterial(
        MeshInstance3D drawable,
        string where)
    {
        int surfaces = drawable.Mesh.GetSurfaceCount();
        Material? active = surfaces > 0 ? drawable.GetActiveMaterial(0) : null;
        for (int surface = 1; surface < surfaces; ++surface)
        {
            if (drawable.GetActiveMaterial(surface) != active)
            {
                m_log($"warning: {where}: its mesh's surfaces have different materials; the mesh is exported as one and drawn in the first surface's");
                break;
            }
        }
        if (active is EgMaterial material)
            return material;
        string has = active == null ? "has no material" : $"has a {active.GetClass()} for its material";
        throw new EgSceneException($"{where}: {has}; a drawable needs an EgMaterial, as its Material Override, a Surface Material Override or the mesh's own");
    }

    /// <summary>The name a material has in the file, adding it to the file's at its first use.</summary>
    private string MaterialOf(
        EgMaterial material,
        string where)
    {
        if (m_materialNames.TryGetValue(material.GetInstanceId(), out string? known))
            return known;

        // Its Resource Name, else its file's name, else its id in the scene that holds it.
        string path = material.ResourcePath;
        int inScene = path.IndexOf("::", StringComparison.Ordinal);
        string name = !string.IsNullOrEmpty(material.ResourceName) ? material.ResourceName
            : inScene >= 0 ? path[(inScene + 2)..]
            : Path.GetFileNameWithoutExtension(path);
        if (string.IsNullOrEmpty(name))
            throw new EgSceneException($"{where}: its material has no name; give it one (Resource > Name) or save it as a file");
        if (m_materials.TryGetValue(name, out var other))
        {
            string from = string.IsNullOrEmpty(other.Source.ResourcePath) ? "another" : other.Source.ResourcePath;
            throw new EgSceneException($"{where}: its material and {from} would both be the material \"{name}\"; rename one (Resource > Name)");
        }

        Color diffuse = material.Diffuse;
        if (!(diffuse.R >= 0 && diffuse.R <= 1 && diffuse.G >= 0 && diffuse.G <= 1 && diffuse.B >= 0 && diffuse.B <= 1))
            throw new EgSceneException($"{where}: the material \"{name}\" has a diffuse colour outside 0 to 1");
        int shader = Array.IndexOf(Enum.GetValues<EgShader>(), material.EgShader);
        if (shader < 0)
            throw new EgSceneException($"{where}: the material \"{name}\" has no shader (Eg Shader is {(int)material.EgShader})");
        var converted = new EgSceneMaterial
        {
            Name = name,
            Shader = EgSceneMaterial.Shaders[shader],
            Diffuse = [diffuse.R, diffuse.G, diffuse.B],
            SpecularPower = material.SpecularPower,
            FresnelFalloff = material.FresnelFalloff,
            Texture = material.Texture == null ? null : material.TextureName,
        };
        Vector4[] custom = [material.P0, material.P1, material.P2, material.P3, material.P4, material.P5, material.P6, material.P7];
        for (int i = 0; i < 8; ++i)
            converted.Custom[i] = [custom[i].X, custom[i].Y, custom[i].Z, custom[i].W];

        m_materialNames.Add(material.GetInstanceId(), name);
        m_materials.Add(name, (material, converted));
        return name;
    }

    /// <summary>
    /// Refuses a material whose shader reads a vertex attribute the mesh is exported without:
    /// - ShaderDTS lights by the normal, and with a texture reads the texture coordinates;
    /// - ShaderVT reads the texture coordinates with a texture and the vertex colours without.
    /// A custom shader's needs are not known here.
    /// </summary>
    private void CheckShader(
        EgMaterial material,
        string name,
        string mesh,
        string where)
    {
        EgMeshAttributes has = m_meshes.Attributes(mesh);
        (EgMeshAttributes Attribute, string What)? needs = material.EgShader switch
        {
            EgShader.ShaderDTS when !has.HasFlag(EgMeshAttributes.Normal) => (EgMeshAttributes.Normal, "normals"),
            EgShader.ShaderDTS or EgShader.ShaderVT when material.Texture != null && !has.HasFlag(EgMeshAttributes.ST0) => (EgMeshAttributes.ST0, "texture coordinates (ST0)"),
            EgShader.ShaderVT when material.Texture == null && !has.HasFlag(EgMeshAttributes.Color) => (EgMeshAttributes.Color, "vertex colours"),
            _ => null,
        };
        if (needs != null)
            throw new EgSceneException($"{where}: the material \"{name}\" is {material.EgShader}, which needs {needs.Value.What}, and the mesh \"{mesh}\" is exported without them; tick them in {mesh}.tres or use another shader");
    }

    // A node's transform as the file has it: in endgame's axes (z up), not Godot's (EgAxes). It
    // is taken apart as Godot has it first, for the sake of what is refused: a scale of (1, 2, 1)
    // is then named in the order Godot's inspector shows it, and not as endgame's (1, 1, 2).
    private static EgSceneTransform Decompose(
        Transform3D transform,
        string where)
    {
        FromMatrix(transform, where);
        return FromMatrix(EgAxes.ToEndgame(transform), where);
    }

    private static EgSceneTransform FromMatrix(
        Transform3D transform,
        string where)
    {
        Basis basis = transform.Basis;
        return EgSceneTransform.FromMatrix(
            [basis.Column0.X, basis.Column0.Y, basis.Column0.Z],
            [basis.Column1.X, basis.Column1.Y, basis.Column1.Z],
            [basis.Column2.X, basis.Column2.Y, basis.Column2.Z],
            [transform.Origin.X, transform.Origin.Y, transform.Origin.Z],
            where);
    }

    private static Node3D? FirstSpatial(Node node)
    {
        foreach (Node child in node.GetChildren())
        {
            if (child is Node3D spatial)
                return spatial;
            Node3D? deeper = FirstSpatial(child);
            if (deeper != null)
                return deeper;
        }
        return null;
    }

    private static void Count(
        SortedDictionary<string, int> classes,
        string name)
    {
        classes[name] = classes.GetValueOrDefault(name) + 1;
    }
}
