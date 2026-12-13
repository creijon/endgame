// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#if TOOLS
using System;
using Godot;

namespace Endgame;

/// <summary>
/// The editor side: a Tools menu entry that runs the same export the build does, into the
/// directory named by the endgame/export/output_directory project setting.
/// </summary>
[Tool]
public partial class EndgamePlugin : EditorPlugin
{
    private const string MenuItem = "Export PS2 assets";

    public override void _EnterTree()
    {
        AddToolMenuItem(MenuItem, Callable.From(ExportAll));
    }

    public override void _ExitTree()
    {
        RemoveToolMenuItem(MenuItem);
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
#endif
