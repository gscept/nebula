#pragma once
//------------------------------------------------------------------------------
/**
    The vegetation context handles rendering of grass, trees and other types of vegetation

    @copyright
    (C) 2020 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "graphics/graphicscontext.h"
#include "resources/resource.h"
#include "ids/idallocator.h"

#include "gpulang/render/vegetation/shaders/vegetation.h"

namespace Vegetation
{

ID_32_TYPE(VegetationBiomeId);
struct VegetationMeshSetup
{
    IO::Path mask = IO::Path::FolderAndFile("tex", "system/black");             // expects a 1 channel texture
    IO::Path model = IO::Path::FolderAndFile("mdl", "system/box");
    float slopeThreshold = 1.0f;                                                       // slope threshold in percentage
    float heightThreshold = 100000.0f;                                                 // height threshold in absolute height
    float density = 1.0f;                                                              // plants per square meter where the mask is 1, at most 9
    float minScale = 1.0f;                                                             // each plant is scaled by a random factor
    float maxScale = 1.0f;                                                             // between these
    float normalAlignment = 1.0f;                                                      // 0 upright, 1 tilted to the ground
};

struct ShaderSet
{
    CoreGraphics::ShaderProgramId depthShader, mainShader;
};

class VegetationContext : public Graphics::GraphicsContext
{
    __DeclareContext();
public:

    /// constructor
    VegetationContext();
    /// destructor
    ~VegetationContext();

    /// create vegetation context
    static void Create();
    /// discard vegetation context
    static void Discard();

    /// Setup vegetation context
    static void Setup(const Graphics::GraphicsEntityId id);
    
    /// Setup a new mesh
    static uint SetupMesh(const Graphics::GraphicsEntityId id, const VegetationMeshSetup& setup);

#if WITH_NEBULA_EDITOR
    /// Set the model
    static void SetModel(const Graphics::GraphicsEntityId id, uint index, const IO::Path& model);
    /// Set the mask to use for the vegetation
    static void SetMask(const Graphics::GraphicsEntityId id, uint index, CoreGraphics::TextureId mask);
    /// Set the vegetation density
    static void SetDensity(const Graphics::GraphicsEntityId id, uint index, const float density);
    /// set the range a mesh's plants are scaled in
    static void SetScale(const Graphics::GraphicsEntityId id, uint index, const float minScale, const float maxScale);
    /// set how far a mesh's plants tilt to the ground's normal, 0 upright, 1 fully
    static void SetNormalAlignment(const Graphics::GraphicsEntityId id, uint index, const float alignment);
#endif

    /// Invalidate terrain related resources
    static void Invalidate(const Graphics::GraphicsEntityId id);
    /// forget the meshes, SetupMesh starts at index 0 again. What an editor does to set the plants up anew
    static void ClearMeshes(const Graphics::GraphicsEntityId id);
    /// update resources
    static void UpdateViewResources(const Graphics::ViewId view, const Graphics::FrameContext& ctx);
private:

    /// allocate a new slice for this context
    static Graphics::ContextEntityId Alloc();
    /// deallocate a slice
    static void Dealloc(Graphics::ContextEntityId id);

    enum LoadedBits
    {
        Model,
        Material
    };

    struct VegetationInstanceInfo
    {
        /// the terrain entity the vegetation grows on, its height map is read from it every frame
        Graphics::GraphicsEntityId terrain;
        CoreGraphics::TextureId heightMap;
        float minHeight, maxHeight;
        float worldSizeX, worldSizeZ;

        Vegetation::MeshInfo meshInfos[Vegetation::MAX_MESH_INFOS];
        Ids::IdPool meshInfoPool;
        CoreGraphics::BufferId meshInfoBuffer;

        CoreGraphics::ResourceTableId systemResourceTable;
        CoreGraphics::BufferId systemUniforms;

        Util::FixedArray<CoreGraphics::BufferId> meshDrawCallsBuffer;
        Util::FixedArray<CoreGraphics::BufferId> meshArgumentsBuffer;
        Util::FixedArray<CoreGraphics::ResourceTableId> argumentsTable;

        Util::FixedArray<CoreGraphics::BufferId> drawCountBuffer;

        IndexT meshMaskCount = 0;

        CoreGraphics::VertexLayoutId meshVertexLayouts[MAX_MESH_INFOS];
        SizeT meshVertexPositionOffsets[MAX_MESH_INFOS];
        SizeT meshVertexAttributeOffsets[MAX_MESH_INFOS];
        SizeT meshIndexOffsets[MAX_MESH_INFOS];
        ShaderSet shaderSet[MAX_MESH_INFOS];

        /// true from Setup until the entity is deregistered. A slot the allocator keeps for reuse
        /// is not live, and the frame's passes skip it
        bool live = false;
    };

    enum
    {
        Vegetation_InstanceInfo,
        Vegetation_SlopeThreshold,
        Vegetation_HeightThreshold
    };

    typedef Ids::IdAllocator<
        VegetationInstanceInfo,
        float, 
        float
    > VegetationAllocator;
    static VegetationAllocator vegetationAllocator;
};

} // namespace Vegetation
