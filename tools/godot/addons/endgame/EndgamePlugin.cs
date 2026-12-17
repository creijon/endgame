// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#if TOOLS
using System;
using Godot;

namespace Endgame;

/// <summary>
/// The editor side: a Tools menu entry that runs the same export the build does, into the
/// directory named by the endgame/export/output_directory project setting, and the inspector
/// labels Godot would otherwise spell its own way.
/// </summary>
[Tool]
public partial class EndgamePlugin : EditorPlugin
{
    private const string MenuItem = "Export PS2 assets";

    private EgMeshExportInspector? m_meshInspector;

    public override void _EnterTree()
    {
        AddToolMenuItem(MenuItem, Callable.From(ExportAll));
        m_meshInspector = new EgMeshExportInspector();
        AddInspectorPlugin(m_meshInspector);
    }

    public override void _ExitTree()
    {
        RemoveToolMenuItem(MenuItem);
        if (m_meshInspector != null)
            RemoveInspectorPlugin(m_meshInspector);
        m_meshInspector = null;
    }

    private static void ExportAll()
    {
        string outDir = AssetExporter.OutputDirectory();
        try
        {
            AssetExporter.Counts written = AssetExporter.ExportAll(AssetExporter.AssetRoot, outDir, GD.Print);
            GD.Print($"endgame: {written} exported to {outDir}");
        }
        catch (Exception error) when (AssetExporter.IsReport(error))
        {
            GD.PushError($"endgame: {error.Message}");
        }
        catch (Exception error)
        {
            GD.PushError($"endgame: {error}");
        }
    }
}

/// <summary>
/// Labels the texture coordinate check boxes of an EgMeshExport "ST0" and "ST1". Left to itself the
/// inspector makes a label out of the property's name, and writes these as words.
/// </summary>
[Tool]
public partial class EgMeshExportInspector : EditorInspectorPlugin
{
    private bool m_instantiating;

    public override bool _CanHandle(GodotObject @object)
    {
        return @object is EgMeshExport;
    }

    public override bool _ParseProperty(
        GodotObject @object,
        Variant.Type type,
        string name,
        PropertyHint hintType,
        string hintString,
        PropertyUsageFlags usageFlags,
        bool wide)
    {
        // InstantiatePropertyEditor() asks the inspector plugins first, this one among them, so
        // the call from inside it is declined and gets the ordinary check box.
        if (m_instantiating || (name != nameof(EgMeshExport.ST0) && name != nameof(EgMeshExport.ST1)))
            return false;
        m_instantiating = true;
        EditorProperty editor = EditorInspector.InstantiatePropertyEditor(@object, type, name, hintType, hintString, (uint)usageFlags, wide);
        m_instantiating = false;
        AddPropertyEditor(name, editor, false, name);
        return true;
    }
}
#endif
