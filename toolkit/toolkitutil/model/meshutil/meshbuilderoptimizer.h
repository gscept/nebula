#pragma once
//------------------------------------------------------------------------------
/**
    @class ToolkitUtil::MeshBuilderOptimizer

    Mesh optimization and LOD generation for MeshBuilder meshes, using meshoptimizer.

    Both functions work per primitive group: triangles never move between groups,
    and the output has the same groups in the same order, so the material bound
    to group i is still valid for group i.

    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "model/meshutil/meshbuilder.h"

namespace ToolkitUtil
{

class MeshBuilderOptimizer
{
public:
    /// Weights and options for GenerateLod
    struct LodSettings
    {
        /// Weights of the vertex attributes in the simplification error, relative to position.
        /// An attribute only counts if the mesh has its component.
        float normalWeight = 0.5f;
        float uvWeight = 1.0f;
        float secondUvWeight = 0.5f;
        float colorWeight = 0.5f;
        /// Keep the vertices on open borders of the mesh in place
        bool lockBorders = false;
        /// Remove small disconnected parts when the error budget allows it
        bool prune = false;
        /// Allow collapses across normal and tangent seams, for faceted (hard-edged) meshes that don't reduce otherwise.
        /// Texture seams (uv, second uv, color) stay protected. A corner keeps the normal of the vertex it collapses to,
        /// so faceted results need their normals recomputed afterwards.
        bool permissive = false;
    };

    /// Result of GenerateLod
    struct LodResult
    {
        SizeT sourceTriangles = 0;
        SizeT numTriangles = 0;
        /// Largest error over all groups, relative to the extents of the whole mesh
        float relativeError = 0.0f;
        /// Largest error over all groups, in mesh units
        float absoluteError = 0.0f;
        /// Number of triangles per primitive group, in group order
        Util::Array<SizeT> groupTriangles;
    };

    /// Reorder the triangles of each primitive group for the vertex cache and overdraw, then reorder
    /// vertices for fetch locality and drop the vertices no triangle references
    static void OptimizeForRendering(MeshBuilder& mesh);

    /// Simplify src into out to about targetRatio of the triangles of each group (0..1), without exceeding targetError
    /// (relative to the extents of the whole mesh, 0.01 = 1%). Simplification only removes vertices, so skin weights and all
    /// other attributes stay exact. Vertices shared by several groups (also by position) are locked, so groups don't open
    /// cracks between each other. out is rendering-optimized and holds only the vertices it uses.
    static LodResult GenerateLod(const MeshBuilder& src, float targetRatio, float targetError, MeshBuilder& out, const LodSettings& settings);
    /// GenerateLod with default LodSettings
    static LodResult GenerateLod(const MeshBuilder& src, float targetRatio, float targetError, MeshBuilder& out);

private:
    /// Flat index buffer and float3 positions of the mesh, in the layout meshoptimizer expects
    static void GetIndicesAndPositions(const MeshBuilder& mesh, Util::FixedArray<uint>& indices, Util::FixedArray<float>& positions);
};

//------------------------------------------------------------------------------
/**
*/
inline MeshBuilderOptimizer::LodResult
MeshBuilderOptimizer::GenerateLod(const MeshBuilder& src, float targetRatio, float targetError, MeshBuilder& out)
{
    return GenerateLod(src, targetRatio, targetError, out, LodSettings());
}

} // namespace ToolkitUtil
