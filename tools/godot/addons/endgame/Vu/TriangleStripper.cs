// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

using System.Collections.Generic;

namespace Endgame.Vu;

/// <summary>One vertex of a strip: its index, and whether the GS draws a triangle when it arrives.</summary>
public readonly record struct StripVertex(
    int Vertex,
    bool Kick);

/// <summary>
/// A run of triangles in which each shares an edge with the next. ExitEdges[i] is the edge of
/// Triangles[i] that leads to Triangles[i + 1], so there is one fewer than there are triangles.
/// Edge e of a triangle runs from its vertex e to its vertex e + 1.
/// </summary>
public sealed class TrianglePath
{
    public required int[] Triangles { get; init; }

    public required int[] ExitEdges { get; init; }
}

/// <summary>
/// Turns a triangle list into triangle strips for the GS.
///
/// A GS strip draws a triangle from each new vertex and the two before it, so a strip leaves a
/// triangle by the edge between its last two vertices. Leaving by the other free edge costs one
/// vertex: the older of the two is sent again with ADC set, which draws nothing and puts it back
/// in front (a "turn" below). Starting a new strip costs two vertices, also sent with ADC set. So
/// the vertices a mesh costs are its triangles, plus one for each turn, plus two for each strip,
/// and the job is to cover the mesh with as few runs, turning as rarely, as can be found.
///
/// BuildPaths finds the runs with the method SGI's tomesh used: start from the triangle with the
/// fewest unused neighbours and keep stepping to the neighbour with the fewest, which uses up the
/// triangles that are about to be cut off before they become strips of their own; between equals
/// it prefers the step that needs no turn. Emit then writes a run out as vertices.
///
/// Only triangles that agree about their shared edge are neighbours: one must run along it in the
/// opposite direction to the other, and no third triangle may use it. That keeps every strip's
/// winding consistent, and makes anything non-manifold simply end a strip.
/// </summary>
public sealed class TriangleStripper
{
    private readonly int[] _triangles;     // three vertex indices per triangle
    private readonly int[] _neighbour;     // per edge: the triangle on the other side, or -1
    private readonly int[] _neighbourEdge; // per edge: which of that triangle's edges it is

    public TriangleStripper(int[] triangles)
    {
        _triangles = triangles;
        int slots = triangles.Length;
        _neighbour = new int[slots];
        _neighbourEdge = new int[slots];

        // Each directed edge to the one triangle edge that has it, or to -2 when several do. (The
        // key is a pair and not the two indices in one number: a number's hash is its halves
        // XORed, and neighbouring vertices have neighbouring indices, so the edges would collide.)
        var owner = new Dictionary<(int, int), int>(slots);
        for (int slot = 0; slot < slots; ++slot)
        {
            (int, int) key = (Tail(slot), Head(slot));
            owner[key] = owner.ContainsKey(key) ? -2 : slot;
        }
        for (int slot = 0; slot < slots; ++slot)
        {
            _neighbour[slot] = -1;
            _neighbourEdge[slot] = -1;
            if (owner[(Tail(slot), Head(slot))] != slot)
                continue;
            if (owner.TryGetValue((Head(slot), Tail(slot)), out int twin) && twin >= 0)
            {
                _neighbour[slot] = twin / 3;
                _neighbourEdge[slot] = twin % 3;
            }
        }
    }

    public int TriangleCount => _triangles.Length / 3;

    private int Vertex(
        int triangle,
        int corner)
    {
        return _triangles[triangle * 3 + corner % 3];
    }

    private int Tail(int slot) => _triangles[slot];

    private int Head(int slot) => _triangles[slot - slot % 3 + (slot % 3 + 1) % 3];

    /// <summary>The vertex a triangle's entry and exit edges share: the one the strip pivots on.</summary>
    private int Pivot(
        int triangle,
        int entry,
        int exit)
    {
        return exit == (entry + 1) % 3 ? Vertex(triangle, exit) : Vertex(triangle, entry);
    }

    /// <summary>Covers every triangle with runs, in the order they should be drawn.</summary>
    public List<TrianglePath> BuildPaths()
    {
        int count = TriangleCount;
        var visited = new bool[count];
        var degree = new int[count]; // unused neighbours
        var buckets = new List<int>[4];
        for (int d = 0; d < 4; ++d)
            buckets[d] = new List<int>();
        for (int t = count - 1; t >= 0; --t)
        {
            for (int e = 0; e < 3; ++e)
            {
                if (_neighbour[t * 3 + e] >= 0)
                    ++degree[t];
            }
            buckets[degree[t]].Add(t);
        }

        void Visit(int triangle)
        {
            visited[triangle] = true;
            for (int e = 0; e < 3; ++e)
            {
                int other = _neighbour[triangle * 3 + e];
                if (other >= 0 && !visited[other])
                    buckets[--degree[other]].Add(other);
            }
        }

        // The unused triangle with the fewest unused neighbours. A triangle is pushed again each
        // time its count drops, so entries that no longer describe their triangle are skipped.
        int TakeSeed()
        {
            for (int d = 0; d < 4; ++d)
            {
                List<int> bucket = buckets[d];
                while (bucket.Count > 0)
                {
                    int t = bucket[^1];
                    bucket.RemoveAt(bucket.Count - 1);
                    if (!visited[t] && degree[t] == d)
                        return t;
                }
            }
            return -1;
        }

        // Steps from a triangle already in the run to unused neighbours until there are none.
        // steps gets the triangles reached, exits the edge each one was reached by, as an edge of
        // the triangle before it.
        void Walk(
            int start,
            int entry,
            int previousPivot,
            List<int> steps,
            List<int> exits)
        {
            int current = start;
            while (true)
            {
                int bestEdge = -1;
                int bestDegree = 0;
                int bestTurn = 0;
                int bestPivot = -1;
                for (int e = 0; e < 3; ++e)
                {
                    if (e == entry)
                        continue;
                    int candidate = _neighbour[current * 3 + e];
                    if (candidate < 0 || visited[candidate])
                        continue;
                    // The first triangle of a run has no entry; its exit edge's tail stands in for
                    // the pivot, which is what Emit makes of it when the run starts on an even vertex.
                    int pivot = entry >= 0 ? Pivot(current, entry, e) : Vertex(current, e);
                    int turn = entry >= 0 && pivot == previousPivot ? 1 : 0;
                    if (bestEdge < 0 || degree[candidate] < bestDegree || (degree[candidate] == bestDegree && turn < bestTurn))
                    {
                        bestEdge = e;
                        bestDegree = degree[candidate];
                        bestTurn = turn;
                        bestPivot = pivot;
                    }
                }
                if (bestEdge < 0)
                    return;
                int next = _neighbour[current * 3 + bestEdge];
                exits.Add(bestEdge);
                steps.Add(next);
                Visit(next);
                entry = _neighbourEdge[current * 3 + bestEdge];
                previousPivot = bestPivot;
                current = next;
            }
        }

        var paths = new List<TrianglePath>();
        var forward = new List<int>();
        var forwardExits = new List<int>();
        var backward = new List<int>();
        var backwardExits = new List<int>();
        for (int seed = TakeSeed(); seed >= 0; seed = TakeSeed())
        {
            Visit(seed);
            forward.Clear();
            forwardExits.Clear();
            backward.Clear();
            backwardExits.Clear();
            Walk(seed, -1, -1, forward, forwardExits);

            // Then the other way from the seed, as if the run had arrived through its first exit.
            if (forward.Count > 0)
            {
                int pivot = -1;
                if (forward.Count > 1)
                    pivot = Pivot(forward[0], _neighbourEdge[seed * 3 + forwardExits[0]], forwardExits[1]);
                Walk(seed, forwardExits[0], pivot, backward, backwardExits);
            }

            int length = backward.Count + 1 + forward.Count;
            var triangles = new int[length];
            var exitEdges = new int[length - 1];
            int at = 0;
            for (int k = backward.Count - 1; k >= 0; --k)
            {
                // backward[k] was reached from the triangle before it in the walk; drawn the other
                // way round, it leaves by its own side of that edge.
                int before = k > 0 ? backward[k - 1] : seed;
                triangles[at] = backward[k];
                exitEdges[at] = _neighbourEdge[before * 3 + backwardExits[k]];
                ++at;
            }
            triangles[at] = seed;
            for (int k = 0; k < forward.Count; ++k)
            {
                exitEdges[at] = forwardExits[k];
                triangles[++at] = forward[k];
            }
            paths.Add(new TrianglePath { Triangles = triangles, ExitEdges = exitEdges });
        }
        return paths;
    }

    /// <summary>
    /// Appends a run's vertices to output. The first two have Kick false, as does every vertex
    /// repeated for a turn; each of the others draws one triangle of the run.
    ///
    /// Winding goes by position: the triangle a vertex completes is taken to be (two before, one
    /// before, itself) when the vertex stands at an even place and (one before, two before,
    /// itself) at an odd one, and either way it comes out as the mesh has it. oddStart says the
    /// run's first vertex stands at an odd place, which mirrors how the first triangle is written.
    /// </summary>
    public void Emit(
        TrianglePath path,
        bool oddStart,
        List<StripVertex> output)
    {
        int[] triangles = path.Triangles;
        int first = triangles[0];
        if (triangles.Length == 1)
        {
            output.Add(new StripVertex(Vertex(first, oddStart ? 1 : 0), false));
            output.Add(new StripVertex(Vertex(first, oddStart ? 0 : 1), false));
            output.Add(new StripVertex(Vertex(first, 2), true));
            return;
        }

        // The first triangle is written so that it ends on its exit edge.
        int exit = path.ExitEdges[0];
        int older = Vertex(first, oddStart ? exit + 1 : exit);
        int newer = Vertex(first, oddStart ? exit : exit + 1);
        output.Add(new StripVertex(Vertex(first, exit + 2), false));
        output.Add(new StripVertex(older, false));
        output.Add(new StripVertex(newer, true));

        for (int i = 1; i < triangles.Length; ++i)
        {
            int triangle = triangles[i];
            int entry = _neighbourEdge[triangles[i - 1] * 3 + path.ExitEdges[i - 1]];
            int apex = Vertex(triangle, entry + 2);
            if (i + 1 < triangles.Length)
            {
                // The exit edge joins the apex to one of the two vertices the strip is holding.
                // If that is the newer one the strip runs straight on; if the older, it turns.
                exit = path.ExitEdges[i];
                int held = Vertex(triangle, exit) == apex ? Vertex(triangle, exit + 1) : Vertex(triangle, exit);
                if (held == older)
                    output.Add(new StripVertex(older, false));
                else
                    older = newer;
            }
            output.Add(new StripVertex(apex, true));
            newer = apex;
        }
    }
}
