#pragma once
//------------------------------------------------------------------------------
/**
    A model context bind a ModelInstance to a model, which allows it to be rendered using an .n3 file.

    @copyright
    (C) 2017-2020 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "graphics/graphicscontext.h"
#include "graphics/graphicsserver.h"
#include "core/singleton.h"
#include "resources/resourceid.h"
#include "resources/resourceserver.h"
#include "coregraphics/resourcetable.h"
#include "model.h"
#include "nodes/modelnode.h"
namespace Jobs
{
    struct JobFuncContext;
    struct JobSyncId;
};

namespace Materials
{
    struct MaterialId;
};

namespace CoreGraphics
{
    struct MeshId;
};

namespace Visibility
{
    class VisibilityContext;
};

namespace Raytracing
{
    class RaytracingContext;
};

namespace Models
{

enum class NodeInstanceFlags
{
    NodeInstance_Active = N_BIT(1)              // If set, node is active to render
    , NodeInstance_LodActive = N_BIT(2)         // If set, the node's LOD is active
    , NodeInstance_AlwaysVisible = N_BIT(3)     // Should always resolve to being visible by visibility
    , NodeInstance_Visible = N_BIT(4)           // Set to true if any observer sees it
    , NodeInstance_Moved = N_BIT(5)
    , NodeInstance_CustomInstances = N_BIT(6)   // The node's draw modifiers decide what it instances, so it isn't drawn together with others
    , NodeInstance_Mirrored = N_BIT(7)          // The node's transform mirrors it, which turns its triangles around
};
__ImplementEnumBitOperators(NodeInstanceFlags);

class ModelContext : public Graphics::GraphicsContext
{
    __DeclareContext();
public:
    struct MaterialInstanceContext;

    /// constructor
    ModelContext();
    /// destructor
    virtual ~ModelContext();

    /// create context
    static void Create();

    /// Setup from a model resource
    static void Setup(
        const Graphics::GraphicsEntityId id
        , const Resources::ResourceName& name
        , const Util::StringAtom& tag
        , std::function<void()> finishedCallback
        , const Graphics::StageMask stage = Graphics::PRIMARY_STAGE_MASK | Graphics::SHADOW_STAGE_MASK
    );

    /// Setup from a model resource
    static void Setup(
        const Graphics::GraphicsEntityId id
        , const IO::Path& urn
        , const Util::StringAtom& tag
        , std::function<void()> finishedCallback
        , const Graphics::StageMask stage = Graphics::PRIMARY_STAGE_MASK | Graphics::SHADOW_STAGE_MASK
    );
    /// Setup with a mesh and material
    static void Setup(
        const Graphics::GraphicsEntityId id
        , const Math::mat4 transform
        , const Materials::MaterialId material
        , const CoreGraphics::MeshId mesh
        , const IndexT primitiveGroup
        , const Graphics::StageMask stageMask = Graphics::PRIMARY_STAGE_MASK | Graphics::SHADOW_STAGE_MASK
        , const Util::String debugName = ""
    );
    /// Setup with a list of meshes, materials, bounding boxes and transforms
    static void Setup(
        const Graphics::GraphicsEntityId id
        , const Util::Array<Math::mat4>& transforms
        , const Util::Array<CoreGraphics::MeshId>& meshes
        , const Util::Array<Materials::MaterialId>& materials
        , const Util::Array<IndexT>& primitiveGroups
        , const Graphics::StageMask stageMask = Graphics::PRIMARY_STAGE_MASK | Graphics::SHADOW_STAGE_MASK
        , const Util::String debugName = ""
    );

    /// change model for existing entity
    static void ChangeModel(const Graphics::GraphicsEntityId id, const Resources::ResourceName& name, const Util::StringAtom& tag, std::function<void()> finishedCallback);
    /// Changes the material for the first node in the model
    static void ChangeMaterial(const Graphics::GraphicsEntityId id, const Materials::MaterialId material);
    /// Changes the material for a specific node in the model, use GetNodeIndex to lookup by name
    static void ChangeMaterial(const Graphics::GraphicsEntityId id, IndexT node, const Materials::MaterialId material);
    /// Shows or hides a single named node (skin) of a model entity
    static bool SetNodeVisible(const Graphics::GraphicsEntityId id, const Util::StringAtom& name, bool visible);

#if WITH_NEBULA_EDITOR
    static void ChangeMaterialOnModels(const Models::ModelId mdlId, IndexT node, const Materials::MaterialId material);
#endif
    
    /// Get model
    static const Models::ModelId GetModel(const Graphics::GraphicsEntityId id);

    /// set the transform for a model
    static void SetTransform(const Graphics::GraphicsEntityId id, const Math::mat4& transform);
    /// get the transform for a model
    static Math::mat4 GetTransform(const Graphics::GraphicsEntityId id);
    /// get the transform for a model
    static Math::mat4 GetTransform(const Graphics::ContextEntityId id);
    
    /// Set the stage where this model can be seen
    static void SetStageMask(const Graphics::GraphicsEntityId id, const Graphics::StageMask stageMask);

    /// Compute the bounding box for a model
    static Math::bbox ComputeBoundingBox(const Graphics::GraphicsEntityId id);

    /// Get node index based on name
    static IndexT GetNodeIndex(const Graphics::GraphicsEntityId id, const Util::StringAtom& name);
    /// Setup material instance context
    static MaterialInstanceContext& SetupMaterialInstanceContext(const Graphics::GraphicsEntityId id, const IndexT nodeIndex, const MaterialTemplatesGPULang::BatchGroup batch);
    /// Setup material instance context
    static MaterialInstanceContext& SetupMaterialInstanceContext(const Graphics::GraphicsEntityId id, const MaterialTemplatesGPULang::BatchGroup batch);
    /// Allocate constant memory for instance constants in this frame
    static CoreGraphics::ConstantBufferOffset AllocateInstanceConstants(const Graphics::GraphicsEntityId id, const IndexT nodeIndex, const Materials::BatchIndex batch);
    /// Allocate constant memory for instance constants in this frame
    static CoreGraphics::ConstantBufferOffset AllocateInstanceConstants(const Graphics::GraphicsEntityId id, const Materials::BatchIndex batch);

    /// Set all nodes in the model to always be visible
    static void SetAlwaysVisible(const Graphics::GraphicsEntityId id);

    /// runs before frame is updated
    static void UpdateTransforms(const Graphics::FrameContext& ctx);
    /// Wait for thread work to finish
    static void WaitForWork(const Graphics::FrameContext& ctx);
#ifndef PUBLIC_DEBUG    
    /// debug rendering
    static void OnRenderDebug(uint32_t flags);
#endif

    /// get model
    static const Models::ModelId GetModel(const Graphics::ContextEntityId id);
     
    struct NodeInstanceState
    {
        Util::FixedArray<CoreGraphics::ResourceTableId> resourceTables;
        Materials::MaterialInstanceId materialInstance;
        Util::FixedArray<uint32_t> resourceTableOffsets;
        IndexT instancingConstantsIndex;
        IndexT skinningConstantsIndex;
        IndexT particleConstantsIndex;
    };

    /// How many transform nodes, and how many render nodes, all model instances can have together
    static constexpr uint MaxNodeInstances = 0x7FFFF;
    /// How many ranges of those nodes can be allocated, a model instance has one of each
    static constexpr uint MaxNodeRanges = 0x3FFFF;

    struct ModelInstance
    {
        /// Transforms are only used by the model context to traverse and propagate the transform hierarchy
        struct Transformable
        {
            Util::PinnedArray<MaxNodeInstances, Math::mat4> origTransforms;
            Util::PinnedArray<MaxNodeInstances, Math::mat4> nodeTransforms;
            /// The inverse of nodeTransforms, kept up to date wherever nodeTransforms is written, so the
            /// per-frame constant update doesn't invert every node of a static scene again
            Util::PinnedArray<MaxNodeInstances, Math::mat4> nodeInverseTransforms;
            Util::PinnedArray<MaxNodeInstances, uint32_t> nodeParents;
        } transformable;

        /// The bounding boxes are used by visibility and the states by rendering
        struct Renderable
        {
            Util::PinnedArray<MaxNodeInstances, Math::bbox> nodeBoundingBoxes;
            Util::PinnedArray<MaxNodeInstances, Util::Tuple<float, float>> nodeLodDistances;
            Util::PinnedArray<MaxNodeInstances, float> nodeLods;
            Util::PinnedArray<MaxNodeInstances, float> textureLods;
            Util::PinnedArray<MaxNodeInstances, uint32_t> nodeTransformIndex;
            Util::PinnedArray<MaxNodeInstances, uint64_t> nodeSortId;
            Util::PinnedArray<MaxNodeInstances, NodeInstanceFlags> nodeFlags;
            Util::PinnedArray<MaxNodeInstances, Materials::MaterialId> nodeMaterials;
            Util::PinnedArray<MaxNodeInstances, const MaterialTemplatesGPULang::Entry*> nodeMaterialTemplates;
            Util::PinnedArray<MaxNodeInstances, NodeInstanceState> nodeStates;
            Util::PinnedArray<MaxNodeInstances, Models::NodeType> nodeTypes;
            Util::PinnedArray<MaxNodeInstances, Models::ModelNode*> nodes;
            Util::PinnedArray<MaxNodeInstances, CoreGraphics::MeshId> nodeMeshes;
            Util::PinnedArray<MaxNodeInstances, CoreGraphics::PrimitiveGroup> nodePrimitiveGroup;
            Util::PinnedArray<MaxNodeInstances, IndexT> nodePrimitiveGroupIndex;
            Util::PinnedArray<MaxNodeInstances, Util::Tuple<uint32_t, uint32_t>> nodeDrawModifiers;

            Util::PinnedArray<MaxNodeInstances, void*> nodeSpecialData;
#if NEBULA_GRAPHICS_DEBUG
            Util::PinnedArray<MaxNodeInstances, Util::StringAtom> nodeNames;
#endif
        } renderable;

    };

    struct MaterialInstanceContext
    {
        Materials::BatchIndex batch;
        SizeT constantBufferSize;
    };

    /// Get model node instance states
    static const NodeInstanceRange& GetModelRenderableRange(const Graphics::GraphicsEntityId id);
    /// Get stage for model
    static const Graphics::StageMask GetModelStageMask(const Graphics::GraphicsEntityId id);
    /// Get the renderable range and the stage of a model with a single entity lookup. Returns false for an entity the context doesn't know
    static bool GetModelRenderableRangeAndStageMask(const Graphics::GraphicsEntityId id, NodeInstanceRange& range, Graphics::StageMask& stageMask);
    /// A number that changes whenever a model's renderable range or stage changes, so visibility can keep its node list between frames
    static int GetNodeLayoutVersion();
    /// Get model node instance transformables
    static const NodeInstanceRange& GetModelTransformableRange(const Graphics::GraphicsEntityId id);
    /// Get array to all model node states
    static const Util::Array<NodeInstanceState>& GetModelRenderableStates();
    /// Get array to all model node instace bounding boxes
    static const Util::Array<Math::bbox>& GetModelRenderableBoundingBoxes();
    /// Get array to all model node instance flags
    static const Util::Array<NodeInstanceFlags>& GetModelRenderableFlags();
    /// Get node renderable context
    static const ModelInstance::Renderable& GetModelRenderables();
    /// Get node transformable context
    static const ModelInstance::Transformable& GetModelTransformables();
    /// Get if model is loaded
    static bool IsLoaded(const Graphics::GraphicsEntityId id);

    /// How many nodes have their object data in this frame's object buffer. A node added later in the frame can't be drawn yet
    static SizeT NumFrameObjects;

    static Threading::Interlocked::AtomicCounter ConstantsUpdateCounter;
    static Threading::Interlocked::AtomicCounter TransformsUpdateCounter;

private:
    friend class Visibility::VisibilityContext;
    friend class Raytracing::RaytracingContext;

    static void SetupModel(
        Graphics::GraphicsEntityId gfxId,
        const Util::StringAtom& tag,
        const std::function<void()>& finishedCallback,
        const Graphics::StageMask stageMask,
        Resources::ResourceId mid
    );

    static ModelInstance NodeInstances;
    static Memory::RangeAllocator TransformInstanceAllocator, RenderInstanceAllocator;

    /// Bump the node layout version, see GetNodeLayoutVersion
    static void NodeLayoutChanged();
    static int volatile NodeLayoutVersion;

    enum
    {
        Model_GraphicsEntity,
        Model_Id,
        Model_NodeInstanceRoots,
        Model_NodeInstanceTransform,
        Model_NodeInstanceStates,
        Model_NodeLookup,
        Model_Transform,
        Model_StageMask,
        Model_Dirty,
        Model_FinishedCallback
    };
    typedef Ids::IdAllocator<
        Graphics::GraphicsEntityId,
        Resources::ResourceId,
        Util::Array<uint32_t>,
        NodeInstanceRange,
        NodeInstanceRange,
        Util::Dictionary<Util::StringAtom, IndexT>,
        Math::mat4,         // pending transforms
        Graphics::StageMask,           // stage
        bool,                // transform is dirty
        std::function<void()> // load finished callback
    > ModelContextAllocator;
    static ModelContextAllocator modelContextAllocator;

    static Util::Dictionary<Models::ModelNode*, MaterialInstanceContext> materialInstanceContexts;

    static Threading::Event completionEvent;

    /// allocate a new slice for this context
    static Graphics::ContextEntityId Alloc();
    /// deallocate a slice
    static void Dealloc(Graphics::ContextEntityId id);
};

//------------------------------------------------------------------------------
/**
*/
inline Graphics::ContextEntityId
ModelContext::Alloc()
{
    return modelContextAllocator.Alloc();
}

//------------------------------------------------------------------------------
/**
*/
inline void
ModelContext::Dealloc(Graphics::ContextEntityId id)
{
    // clean up old stuff, but don't deallocate entity. The slot is reused by the next entity, so
    // what it held is cleared, and an entity whose model has not loaded yet has no model and no
    // instance ranges to give back. Its model is discarded when the load finishes and finds the
    // entity gone
    Resources::ResourceId rid = modelContextAllocator.Get<Model_Id>(id.id);

    if (rid != Resources::InvalidResourceId) // decrement model resource
        Resources::DiscardResource(rid);
    modelContextAllocator.Set<Model_Id>(id.id, Resources::InvalidResourceId);

    modelContextAllocator.Get<Model_NodeInstanceRoots>(id.id).Clear();
    modelContextAllocator.Get<Model_NodeLookup>(id.id).Clear();

    // Deallocate material instances
    NodeInstanceRange& transformRange = modelContextAllocator.Get<Model_NodeInstanceTransform>(id.id);
    NodeInstanceRange& stateRange = modelContextAllocator.Get<Model_NodeInstanceStates>(id.id);
    const auto renderableRange = stateRange.allocation;
    for (size_t i = renderableRange.offset; i < renderableRange.offset + renderableRange.size; i++)
    {
        Materials::DestroyMaterialInstance(NodeInstances.renderable.nodeStates[(uint)i].materialInstance);
    }
    if (transformRange.allocation.size > 0)
        TransformInstanceAllocator.Dealloc(transformRange.allocation);
    if (stateRange.allocation.size > 0)
        RenderInstanceAllocator.Dealloc(stateRange.allocation);
    transformRange = NodeInstanceRange{};
    stateRange = NodeInstanceRange{};
    NodeLayoutChanged();

    modelContextAllocator.Dealloc(id.id);
}

//------------------------------------------------------------------------------
/**
*/
inline const Models::NodeInstanceRange&
ModelContext::GetModelRenderableRange(const Graphics::GraphicsEntityId id)
{
    const Graphics::ContextEntityId cid = GetContextId(id);
    return modelContextAllocator.Get<Model_NodeInstanceStates>(cid.id);
}

//------------------------------------------------------------------------------
/**
*/
inline const Graphics::StageMask
ModelContext::GetModelStageMask(const Graphics::GraphicsEntityId id)
{
    const Graphics::ContextEntityId cid = GetContextId(id);
    return modelContextAllocator.Get<Model_StageMask>(cid.id);
}

} // namespace Models
