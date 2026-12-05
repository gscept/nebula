//------------------------------------------------------------------------------
//  meshbuilderoptimizer.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "meshbuilderoptimizer.h"
#include "meshoptimizer.h"

namespace ToolkitUtil
{

//------------------------------------------------------------------------------
/**
    The primitive groups of the mesh, or one group covering all triangles if it has none.
    Groups must not overlap, each triangle is optimized as part of exactly one group.
*/
static Util::Array<MeshBuilderGroup>
GetOptimizationGroups(const MeshBuilder& mesh)
{
    Util::Array<MeshBuilderGroup> groups = mesh.GetPrimitiveGroups();
    if (groups.IsEmpty())
    {
        MeshBuilderGroup whole;
        whole.SetFirstTriangleIndex(0);
        whole.SetNumTriangles(mesh.GetNumTriangles());
        groups.Append(whole);
        return groups;
    }

    Util::Array<MeshBuilderGroup> sorted = groups;
    sorted.SortWithFunc([](const MeshBuilderGroup& lhs, const MeshBuilderGroup& rhs)
    {
        return lhs.GetFirstTriangleIndex() < rhs.GetFirstTriangleIndex();
    });
    IndexT end = 0;
    for (const MeshBuilderGroup& group : sorted)
    {
        n_assert2(group.GetFirstTriangleIndex() >= end, "Primitive groups overlap, they can't be optimized independently");
        end = group.GetFirstTriangleIndex() + group.GetNumTriangles();
        n_assert(end <= mesh.GetNumTriangles());
    }
    return groups;
}

//------------------------------------------------------------------------------
/**
*/
void
MeshBuilderOptimizer::GetIndicesAndPositions(const MeshBuilder& mesh, Util::FixedArray<uint>& indices, Util::FixedArray<float>& positions)
{
    const SizeT numTriangles = mesh.GetNumTriangles();
    const SizeT numVertices = mesh.GetNumVertices();
    indices.Resize(numTriangles * 3);
    for (IndexT i = 0; i < numTriangles; i++)
    {
        const MeshBuilderTriangle& tri = mesh.TriangleAt(i);
        indices[i * 3 + 0] = tri.vertexIndex[0];
        indices[i * 3 + 1] = tri.vertexIndex[1];
        indices[i * 3 + 2] = tri.vertexIndex[2];
    }
    positions.Resize(numVertices * 3);
    for (IndexT i = 0; i < numVertices; i++)
    {
        const Math::vec4& pos = mesh.VertexAt(i).base.position;
        positions[i * 3 + 0] = pos.x;
        positions[i * 3 + 1] = pos.y;
        positions[i * 3 + 2] = pos.z;
    }
}

//------------------------------------------------------------------------------
/**
*/
void
MeshBuilderOptimizer::OptimizeForRendering(MeshBuilder& mesh)
{
    n_assert(mesh.topology == CoreGraphics::PrimitiveTopology::TriangleList);
    const SizeT numVertices = mesh.vertices.Size();
    const SizeT numTriangles = mesh.triangles.Size();
    const SizeT numIndices = numTriangles * 3;

    Util::FixedArray<uint> indices;
    Util::FixedArray<float> positions;
    GetIndicesAndPositions(mesh, indices, positions);

    // Triangle order within each group: vertex cache first, then overdraw, which keeps most of the cache efficiency
    const Util::Array<MeshBuilderGroup> groups = GetOptimizationGroups(mesh);
    Util::FixedArray<uint> scratch(numIndices);
    for (const MeshBuilderGroup& group : groups)
    {
        uint* range = indices.Begin() + group.GetFirstTriangleIndex() * 3;
        const SizeT rangeCount = group.GetNumTriangles() * 3;
        meshopt_optimizeVertexCache(scratch.Begin(), range, rangeCount, numVertices);
        meshopt_optimizeOverdraw(range, scratch.Begin(), rangeCount, positions.Begin(), numVertices, sizeof(float) * 3, 1.05f);
    }

    // Vertex order over the whole mesh, in first-use order of the index buffer. Unreferenced vertices map to ~0u and are dropped.
    Util::FixedArray<uint> remap(numVertices);
    const SizeT numUsedVertices = meshopt_optimizeVertexFetchRemap(remap.Begin(), indices.Begin(), numIndices, numVertices);
    meshopt_remapIndexBuffer(indices.Begin(), indices.Begin(), numIndices, remap.Begin());

    Util::FixedArray<IndexT> sourceVertex(numUsedVertices, InvalidIndex);
    for (IndexT i = 0; i < numVertices; i++)
    {
        if (remap[i] != ~0u)
        {
            sourceVertex[remap[i]] = i;
        }
    }
    Util::Array<MeshBuilderVertex> vertices;
    vertices.Reserve(numUsedVertices);
    for (IndexT i = 0; i < numUsedVertices; i++)
    {
        vertices.Append(mesh.vertices[sourceVertex[i]]);
    }
    mesh.vertices = std::move(vertices);

    for (IndexT i = 0; i < numTriangles; i++)
    {
        mesh.triangles[i].SetVertexIndices(indices[i * 3 + 0], indices[i * 3 + 1], indices[i * 3 + 2]);
    }
}

//------------------------------------------------------------------------------
/**
*/
MeshBuilderOptimizer::LodResult
MeshBuilderOptimizer::GenerateLod(const MeshBuilder& src, float targetRatio, float targetError, MeshBuilder& out, const LodSettings& settings)
{
    n_assert(src.topology == CoreGraphics::PrimitiveTopology::TriangleList);
    n_assert(targetRatio > 0.0f && targetRatio <= 1.0f);
    n_assert(targetError >= 0.0f);
    n_assert(&src != &out);

    const SizeT numVertices = src.vertices.Size();
    Util::FixedArray<uint> indices;
    Util::FixedArray<float> positions;
    GetIndicesAndPositions(src, indices, positions);
    const Util::Array<MeshBuilderGroup> groups = GetOptimizationGroups(src);

    // Attributes in the error metric, packed per vertex: normal, uv, second uv, color
    const MeshBuilderVertex::ComponentMask components = src.componentMask;
    const bool hasNormals = (components & MeshBuilderVertex::Components::Normals) != 0;
    const bool hasUvs = (components & MeshBuilderVertex::Components::Uvs) != 0;
    const bool hasSecondUvs = (components & MeshBuilderVertex::Components::SecondUv) != 0;
    const bool hasColors = (components & MeshBuilderVertex::Components::Color) != 0;
    Util::Array<float> weights;
    if (hasNormals)
    {
        for (IndexT c = 0; c < 3; c++)
        {
            weights.Append(settings.normalWeight);
        }
    }
    if (hasUvs)
    {
        for (IndexT c = 0; c < 2; c++)
        {
            weights.Append(settings.uvWeight);
        }
    }
    if (hasSecondUvs)
    {
        for (IndexT c = 0; c < 2; c++)
        {
            weights.Append(settings.secondUvWeight);
        }
    }
    if (hasColors)
    {
        for (IndexT c = 0; c < 4; c++)
        {
            weights.Append(settings.colorWeight);
        }
    }
    const SizeT numAttributes = weights.Size();
    Util::FixedArray<float> attributes(numVertices * numAttributes);
    for (IndexT i = 0; i < numVertices; i++)
    {
        const MeshBuilderVertex& vtx = src.vertices[i];
        float* dst = attributes.Begin() + i * numAttributes;
        if (hasNormals)
        {
            *dst++ = vtx.attributes.normal.normal.x;
            *dst++ = vtx.attributes.normal.normal.y;
            *dst++ = vtx.attributes.normal.normal.z;
        }
        if (hasUvs)
        {
            *dst++ = vtx.base.uv.x;
            *dst++ = vtx.base.uv.y;
        }
        if (hasSecondUvs)
        {
            *dst++ = vtx.attributes.secondUv.uv2.x;
            *dst++ = vtx.attributes.secondUv.uv2.y;
        }
        if (hasColors)
        {
            *dst++ = vtx.attributes.color.color.x;
            *dst++ = vtx.attributes.color.color.y;
            *dst++ = vtx.attributes.color.color.z;
            *dst++ = vtx.attributes.color.color.w;
        }
    }

    // Vertices at the same position, mapped to the first vertex at that position
    Util::FixedArray<uint> positionRemap(numVertices);
    meshopt_generatePositionRemap(positionRemap.Begin(), positions.Begin(), numVertices, sizeof(float) * 3);
    Util::FixedArray<ubyte> lock(numVertices, 0);

    // Each group is simplified on its own. A position used by more than one group lies on the seam between them,
    // its vertices are locked so both sides collapse onto the same seam and no crack opens.
    if (groups.Size() > 1)
    {
        const IndexT sharedPosition = -2;
        Util::FixedArray<IndexT> positionOwner(numVertices, InvalidIndex);
        for (IndexT g = 0; g < groups.Size(); g++)
        {
            const IndexT first = groups[g].GetFirstTriangleIndex() * 3;
            const IndexT end = first + groups[g].GetNumTriangles() * 3;
            for (IndexT i = first; i < end; i++)
            {
                IndexT& owner = positionOwner[positionRemap[indices[i]]];
                if (owner == InvalidIndex)
                {
                    owner = g;
                }
                else if (owner != g)
                {
                    owner = sharedPosition;
                }
            }
        }
        for (IndexT i = 0; i < numVertices; i++)
        {
            if (positionOwner[positionRemap[i]] == sharedPosition)
            {
                lock[i] |= meshopt_SimplifyVertex_Lock;
            }
        }
    }

    // Permissive simplification may collapse across attribute seams. Texture seams (uv, second uv, color) stay protected,
    // so only normal and tangent seams are crossed: a position is a texture seam if any of its vertices differs from the
    // first vertex at that position in one of those attributes.
    if (settings.permissive)
    {
        Util::FixedArray<bool> textureSeam(numVertices, false);
        for (IndexT i = 0; i < numVertices; i++)
        {
            const MeshBuilderVertex& vtx = src.vertices[i];
            const MeshBuilderVertex& first = src.vertices[positionRemap[i]];
            bool differs = vtx.base.uv.x != first.base.uv.x || vtx.base.uv.y != first.base.uv.y;
            if (hasSecondUvs)
            {
                differs |= vtx.attributes.secondUv.uv2.x != first.attributes.secondUv.uv2.x
                    || vtx.attributes.secondUv.uv2.y != first.attributes.secondUv.uv2.y;
            }
            if (hasColors)
            {
                differs |= vtx.attributes.color.color != first.attributes.color.color;
            }
            if (differs)
            {
                textureSeam[positionRemap[i]] = true;
            }
        }
        for (IndexT i = 0; i < numVertices; i++)
        {
            if (textureSeam[positionRemap[i]])
            {
                lock[i] |= meshopt_SimplifyVertex_Protect;
            }
        }
    }

    // Errors are absolute so every group is measured against the extents of the whole mesh, not its own
    const float scale = meshopt_simplifyScale(positions.Begin(), numVertices, sizeof(float) * 3);
    uint options = meshopt_SimplifySparse | meshopt_SimplifyErrorAbsolute;
    if (settings.lockBorders)
    {
        options |= meshopt_SimplifyLockBorder;
    }
    if (settings.prune)
    {
        options |= meshopt_SimplifyPrune;
    }
    if (settings.permissive)
    {
        options |= meshopt_SimplifyPermissive;
    }

    out.Clear();
    out.topology = src.topology;
    out.componentMask = src.componentMask;
    out.vertices = src.vertices;

    LodResult result;
    result.sourceTriangles = src.triangles.Size();
    Util::Array<MeshBuilderGroup> outGroups;
    Util::FixedArray<uint> simplified(indices.Size());
    for (const MeshBuilderGroup& group : groups)
    {
        const uint* range = indices.Begin() + group.GetFirstTriangleIndex() * 3;
        const SizeT rangeCount = group.GetNumTriangles() * 3;
        const SizeT targetCount = SizeT(group.GetNumTriangles() * targetRatio) * 3;
        float groupError = 0.0f;
        const SizeT numIndices = meshopt_simplifyWithAttributes(
            simplified.Begin(), range, rangeCount,
            positions.Begin(), numVertices, sizeof(float) * 3,
            attributes.Begin(), sizeof(float) * numAttributes, weights.Begin(), numAttributes,
            lock.Begin(), targetCount, targetError * scale, options, &groupError);

        MeshBuilderGroup& outGroup = outGroups.Emplace();
        outGroup.SetFirstTriangleIndex(out.triangles.Size());
        outGroup.SetNumTriangles(numIndices / 3);
        for (IndexT i = 0; i < numIndices; i += 3)
        {
            out.triangles.Append(MeshBuilderTriangle(simplified[i], simplified[i + 1], simplified[i + 2]));
        }
        result.groupTriangles.Append(numIndices / 3);
        result.absoluteError = Math::max(result.absoluteError, groupError);
    }
    out.groups = outGroups;
    result.numTriangles = out.triangles.Size();
    result.relativeError = scale > 0.0f ? result.absoluteError / scale : 0.0f;

    OptimizeForRendering(out);
    return result;
}

} // namespace ToolkitUtil
