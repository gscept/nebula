//------------------------------------------------------------------------------
//  @file cooking.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "physics/cooking.h"
#include "physics/physxstate.h"
#include "math/scalar.h"

using namespace physx;

namespace Physics
{

//------------------------------------------------------------------------------
/**
*/
bool
CookMesh(const MeshGeometryInput& input, PxGeometryHolder& out)
{
    if (input.vertexCount == 0)
    {
        n_warning("CookMesh: empty mesh\n");
        return false;
    }

    switch (input.topology)
    {
        // FIXME, cooking doesnt seem to like our meshes,
        // always create convex hull, even if already convex
        case MeshTopology_Convex:
        case MeshTopology_ConvexHull:
        {
            PxConvexMeshDesc convexDesc;
            convexDesc.points.count = (PxU32)input.vertexCount;
            convexDesc.points.stride = (PxU32)input.positionStride;
            convexDesc.points.data = input.positions.ConstBegin();
            convexDesc.flags = PxConvexFlag::eCOMPUTE_CONVEX;

            PxTolerancesScale scale;
            PxCookingParams params(scale);
            PxDefaultMemoryOutputStream buf;
            PxConvexMeshCookingResult::Enum result;
            if (!PxCookConvexMesh(params, convexDesc, buf, &result) || result != PxConvexMeshCookingResult::eSUCCESS)
            {
                n_warning("CookMesh: convex mesh cook failed: %d\n", (int)result);
                return false;
            }

            PxDefaultMemoryInputData data(buf.getData(), buf.getSize());
            out = PxConvexMeshGeometry(state.physics->createConvexMesh(data));
        }
        break;
        case MeshTopology_Triangles:
        {
            if (input.indexCount == 0 || input.indexCount % 3 != 0 || IndexSize(input.indexType) == 0)
            {
                n_warning("CookMesh: invalid triangle mesh indices\n");
                return false;
            }

            PxTolerancesScale scale;
            PxCookingParams params(scale);
            // disable mesh cleaning - perform mesh validation on development configurations
            //params.meshPreprocessParams |= PxMeshPreprocessingFlag::eDISABLE_CLEAN_MESH;
            // keep the active edge precompute: without it every edge between two coplanar triangles collides like a
            // real edge, which gives bodies lying on a flat mesh slanted contact normals that push them along
            // params.meshPreprocessParams |= PxMeshPreprocessingFlag::eDISABLE_ACTIVE_EDGES_PRECOMPUTE;

            PxTriangleMeshDesc meshDesc;
            meshDesc.points.count = (PxU32)input.vertexCount;
            meshDesc.points.stride = (PxU32)input.positionStride;
            meshDesc.points.data = input.positions.ConstBegin();

            meshDesc.triangles.count = (PxU32)(input.indexCount / 3);
            if (input.indexType == Physics::IndexType::Index16)
            {
                meshDesc.flags |= PxMeshFlag::e16_BIT_INDICES;
            }
            meshDesc.triangles.stride = (PxU32)(Physics::IndexSize(input.indexType) * 3);
            meshDesc.triangles.data = input.indices.ConstBegin();

#if NEBULA_DEBUG
            PxValidateTriangleMesh(params, meshDesc);
#endif
            PxTriangleMesh* triangleMesh = PxCreateTriangleMesh(params, meshDesc, state.physics->getPhysicsInsertionCallback());
            if (triangleMesh == nullptr)
            {
                n_warning("CookMesh: triangle mesh cook failed\n");
                return false;
            }
            out = PxTriangleMeshGeometry(triangleMesh);
        }
        break;
        default:
            n_error("CookMesh: unsupported mesh topology %d", input.topology);
            return false;
    }

    return true;
}

//------------------------------------------------------------------------------
/**
*/
Util::Array<CookedConvex>
CookApproxSkin(const MeshGeometryInput& input)
{
    Util::Array<CookedConvex> cooked;

    n_assert(input.vertexCount > 0);
    n_assert(input.weights.Size() == input.vertexCount * 4);
    n_assert(input.bones.Size() == input.vertexCount);

    Util::Array<physx::PxVec3> targetVertexBuffer(input.vertexCount, 10);

    // find the highest bone the skin data references
    uint maxBone = 0;
    for (SizeT i = 0; i < input.vertexCount; i++)
    {
        if (input.weights[i * 4] > 0.0f)
        {
            maxBone = Math::max(input.bones[i], maxBone);
        }
    }

    // this is super inefficient, but also pointless, so who cares :D
    for (uint currBone = 0; currBone <= maxBone; currBone++)
    {
        targetVertexBuffer.Reset();
        for (SizeT i = 0; i < input.vertexCount; i++)
        {
            if (input.weights[i * 4] > 0.0f && input.bones[i] == currBone)
            {
                targetVertexBuffer.Append({ input.positions[i * 3], input.positions[i * 3 + 1], input.positions[i * 3 + 2] });
            }
        }
        if (targetVertexBuffer.Size() > 0)
        {
            PxConvexMeshDesc convexDesc;
            convexDesc.points.count = (PxU32)targetVertexBuffer.Size();
            convexDesc.points.stride = (PxU32)sizeof(PxVec3);
            convexDesc.points.data = &targetVertexBuffer[0];
            convexDesc.flags = PxConvexFlag::eCOMPUTE_CONVEX;

            PxDefaultMemoryOutputStream buf;
            PxConvexMeshCookingResult::Enum result;
            PxTolerancesScale scale;
            PxCookingParams params(scale);
            PxCookConvexMesh(params, convexDesc, buf, &result);
            if (result == PxConvexMeshCookingResult::eSUCCESS)
            {
                CookedConvex convex;
                PxDefaultMemoryInputData data(buf.getData(), buf.getSize());
                convex.geometry = PxConvexMeshGeometry(state.physics->createConvexMesh(data));
                convex.bone = (IndexT)currBone;
                cooked.Append(convex);
            }
            else
            {
                n_printf("CookApproxSkin: convex mesh failed: %d\n", result);
            }
        }
    }

    return cooked;
}

//------------------------------------------------------------------------------
/**
    The samples are unsigned, 0 is the bottom of the field and 65535 is heightRange above it, the
    same as a unorm heightmap. Physx stores signed 16 bit heights, so the samples are halved into
    0..32767 instead of being reinterpreted, which would turn the upper half of the range negative.
    Halving costs one bit of precision but keeps the field origin at the bottom, so shape poses
    need no hidden vertical offset.

    The input is laid out like an image, samples[z * width + x]. Physx rows run along x and
    columns along z, with sample(row, column) at row * nbColumns + column, so the samples are
    transposed into width rows of height columns.
*/
bool
CookHeightField(const HeightFieldInput& input, float heightRange, float targetSizeX, float targetSizeZ, PxGeometryHolder& out)
{
    if (input.width == 0 || input.height == 0 || input.samples.Size() != input.width * input.height)
    {
        n_warning("CookHeightField: invalid height field dimensions\n");
        return false;
    }

    static constexpr PxReal MaxStoredHeight = 32767.0f;

    Util::Array<physx::PxHeightFieldSample> heightSamples(input.width * input.height, 10);
    heightSamples.Resize(input.width * input.height);
    for (SizeT x = 0; x < input.width; x++)
    {
        for (SizeT z = 0; z < input.height; z++)
        {
            PxHeightFieldSample& sample = heightSamples[x * input.height + z];
            sample.height = (PxI16)(input.samples[z * input.width + x] >> 1);
            sample.materialIndex0 = PxBitAndByte(0);
            sample.materialIndex1 = PxBitAndByte(0);
        }
    }

    PxHeightFieldDesc hfDesc;
    hfDesc.format = PxHeightFieldFormat::eS16_TM;
    hfDesc.nbRows = (PxU32)input.width;
    hfDesc.nbColumns = (PxU32)input.height;
    hfDesc.samples.data = heightSamples.ConstBegin();
    hfDesc.samples.stride = (PxU32)sizeof(PxHeightFieldSample);

    PxHeightField* physxHeightField = PxCreateHeightField(hfDesc);
    if (physxHeightField == nullptr)
    {
        n_warning("CookHeightField: height field creation failed\n");
        return false;
    }

    float sh = heightRange / MaxStoredHeight;
    float sx = targetSizeX / (float)input.width;
    float sz = targetSizeZ / (float)input.height;

    out = PxHeightFieldGeometry(physxHeightField, PxMeshGeometryFlags(), sh, sx, sz);
    return true;
}

} // namespace Physics
//------------------------------------------------------------------------------
