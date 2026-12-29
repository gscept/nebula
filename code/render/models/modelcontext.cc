//------------------------------------------------------------------------------
// modelcontext.cc
// (C) 2017-2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------

#include "modelcontext.h"
#include "resources/resourceserver.h"
#include "nodes/modelnode.h"
#include "models/nodes/primitivenode.h"
#include "graphics/graphicsserver.h"
#include "visibility/visibilitycontext.h"
#include "profiling/profiling.h"
#include "graphics/cameracontext.h"
#include "graphics/view.h"
#include "threading/lockfreequeue.h"
#include "materials/material.h"
#include "materials/materialloader.h"

#if WITH_NEBULA_EDITOR
#include "models/modelloader.h"
#endif

#include "gpulang/render/system_shaders/objects_shared.h"
#include "gpulang/render/system_shaders/particle.h"

#ifndef PUBLIC_BUILD
#include "dynui/im3d/im3dcontext.h"
#endif

using namespace Graphics;
using namespace Resources;
namespace Models
{

ModelContext::ModelContextAllocator ModelContext::modelContextAllocator;
ModelContext::ModelInstance ModelContext::NodeInstances;
__ImplementContext(ModelContext, ModelContext::modelContextAllocator);

Threading::Interlocked::AtomicCounter ModelContext::ConstantsUpdateCounter = 0;
Threading::Interlocked::AtomicCounter ModelContext::TransformsUpdateCounter = 0;
int volatile ModelContext::NodeLayoutVersion = 0;

Memory::RangeAllocator ModelContext::TransformInstanceAllocator, ModelContext::RenderInstanceAllocator;

Util::Dictionary<Models::ModelNode*, ModelContext::MaterialInstanceContext> ModelContext::materialInstanceContexts;

Threading::Event ModelContext::completionEvent;

Threading::LockFreeQueue<std::function<void()>> setupCompleteQueue;

//------------------------------------------------------------------------------
/**
*/
ModelContext::ModelContext()
{
    // empty
}

//------------------------------------------------------------------------------
/**
*/
ModelContext::~ModelContext()
{
    // empty
}

//------------------------------------------------------------------------------
/**
*/
void
ModelContext::Create()
{
    __CreateContext();

    setupCompleteQueue.Resize(MaxNodeRanges);

#ifndef PUBLIC_BUILD
    __bundle.OnRenderDebug = ModelContext::OnRenderDebug;
#endif
    Graphics::GraphicsServer::Instance()->RegisterGraphicsContext(&__bundle, &__state);

    TransformInstanceAllocator = Memory::RangeAllocator(MaxNodeInstances, MaxNodeRanges);
    RenderInstanceAllocator = Memory::RangeAllocator(MaxNodeInstances, MaxNodeRanges);

    // A reloaded material can have another template. Nodes are batched by the template cached for them and sorted by
    // its sort code, so the nodes drawing the material have to be moved to the batches of the new one
    Materials::MaterialLoader* materialLoader = Resources::ResourceServer::Instance()->GetStreamLoader<Materials::MaterialLoader>();
    materialLoader->AddReloadListener(
        [](Resources::ResourceId id)
        {
            const Materials::MaterialId material = id;
            const MaterialTemplatesGPULang::Entry* materialTemplate = Materials::MaterialGetTemplate(material);
            const uint64_t sortCode = Materials::MaterialGetSortCode(material);
            n_assert(sortCode < 0xFFF0000000000000);
            for (SizeT i = 0; i < NodeInstances.renderable.nodeMaterials.Size(); i++)
            {
                if (NodeInstances.renderable.nodeMaterials[i] == material)
                {
                    NodeInstances.renderable.nodeMaterialTemplates[i] = materialTemplate;

                    // The bits below the sort code identify the node, keep them
                    const uint64_t nodeBits = NodeInstances.renderable.nodeSortId[i] & ((1ull << 52) - 1);
                    NodeInstances.renderable.nodeSortId[i] = (sortCode << 52) | nodeBits;
                }
            }
        }
    );

#if WITH_NEBULA_EDITOR
    Models::ModelLoader* loader = Resources::ResourceServer::Instance()->GetStreamLoader<Models::ModelLoader>();
    loader->AddReloadListener(
        [](Resources::ResourceId id)
        {
            const auto& models = modelContextAllocator.GetArray<Model_Id>();
            const auto& graphicsEntities = modelContextAllocator.GetArray<Model_GraphicsEntity>();
            const auto& masks = modelContextAllocator.GetArray<Model_StageMask>();
            const auto& finishedCallbacks = modelContextAllocator.GetArray<Model_FinishedCallback>();
            const auto& ranges = modelContextAllocator.GetArray<Model_NodeInstanceStates>();
            const auto& roots = modelContextAllocator.GetArray<Model_NodeInstanceRoots>();
            const auto& lookups = modelContextAllocator.GetArray<Model_NodeLookup>();
            const auto& transforms = modelContextAllocator.GetArray<Model_NodeInstanceTransform>();
            
            for (SizeT i = 0; i < models.Size(); i++)
            {
                if (models[i] == id)
                {
                    Graphics::GraphicsEntityId gfxId = graphicsEntities[i];

                    // Deallocate material instances
                    const auto& renderableRange = ranges[i].allocation;
                    for (size_t i = renderableRange.offset; i < renderableRange.offset + renderableRange.size; i++)
                    {
                        Materials::DestroyMaterialInstance(NodeInstances.renderable.nodeStates[(uint)i].materialInstance);
                    }
                    
                    // Reset the nodes
                    roots[i].Clear();
                    lookups[i].Clear();
                    TransformInstanceAllocator.Dealloc(transforms[i].allocation);
                    RenderInstanceAllocator.Dealloc(ranges[i].allocation);
                    transforms[i].begin = transforms[i].end = 0;
                    transforms[i].allocation = Memory::RangeAllocation{};
                    ranges[i].begin = ranges[i].end = 0;
                    ranges[i].allocation = Memory::RangeAllocation{};

                    SetupModel(gfxId, "editor", nullptr, masks[i], id);
                }
            }
        }
    );
#endif
}

//------------------------------------------------------------------------------
/**
*/
void
ModelContext::SetupModel(
    Graphics::GraphicsEntityId gfxId,
    const Util::StringAtom& tag,
    const std::function<void()>& finishedCallback,
    const Graphics::StageMask stageMask,
    Resources::ResourceId mid
)
{
    // The entity can be gone by the time its model has loaded, the editor removes one that is
    // dropped and taken back again right away. Nothing holds the model for it then
    const ContextEntityId cid = GetContextId(gfxId);
    if (cid == InvalidContextEntityId)
    {
        if (mid != Resources::InvalidResourceId)
            Resources::DiscardResource(mid);
        return;
    }

    // Go through model nodes and setup instance data
    const Util::Array<Models::ModelNode*>& nodes = Models::ModelGetNodes(mid);

    // Run through nodes and collect transform and renderable nodes
    NodeInstanceRange& transformRange = modelContextAllocator.Get<Model_NodeInstanceTransform>(cid.id);
    NodeInstanceRange& stateRange = modelContextAllocator.Get<Model_NodeInstanceStates>(cid.id);
    Util::Array<uint32_t>& roots = modelContextAllocator.Get<Model_NodeInstanceRoots>(cid.id);
    modelContextAllocator.Set<Model_GraphicsEntity>(cid.id, gfxId);
    modelContextAllocator.Set<Model_StageMask>(cid.id, stageMask);

    Util::Array<Models::ModelNode*> transformNodes;
    Util::Array<Models::ModelNode*> renderNodes;
    Util::Array<uint32_t> nodeIds;
    Util::Dictionary<Models::ModelNode*, uint32_t> nodeLookup;
    for (SizeT i = 0; i < nodes.Size(); i++)
    {
        Models::ModelNode* node = nodes[i];
        if (node->GetBits() & Models::NodeBits::HasStateBit)
        {
            renderNodes.Append(node);

            // Setup ids for pointing state node to its transform
            nodeIds.Append(transformNodes.Size());
        }
        if (node->GetBits() & Models::NodeBits::HasTransformBit)
        {
            nodeLookup.Add(node, transformNodes.Size());
            transformNodes.Append(node);
        }
    }

    // Setup transforms
    transformRange.allocation = TransformInstanceAllocator.Alloc(transformNodes.Size());
    n_assert2(transformNodes.IsEmpty() || transformRange.allocation.offset != Memory::RangeAllocation::OOM, "Too many model node instances, see MaxNodeInstances\n");
    transformRange.begin = (SizeT)transformRange.allocation.offset;
    transformRange.end = (SizeT)transformRange.allocation.offset + transformNodes.Size();
    if (NodeInstances.transformable.nodeParents.Size() < transformRange.end)
    {
        NodeInstances.transformable.nodeParents.Extend(transformRange.end);
        NodeInstances.transformable.origTransforms.Extend(transformRange.end);
        NodeInstances.transformable.nodeTransforms.Extend(transformRange.end);
        NodeInstances.transformable.nodeInverseTransforms.Extend(transformRange.end);
    }

    for (SizeT i = 0; i < transformNodes.Size(); i++)
    {
        const uint index = (uint)transformRange.allocation.offset + i;
        Models::TransformNode* tNode = reinterpret_cast<Models::TransformNode*>(transformNodes[i]);
        Math::transform44 trans;
        trans.setposition(tNode->position);
        trans.setrotate(tNode->rotate);
        trans.setscale(tNode->scale);
        trans.setrotatepivot(tNode->rotatePivot);
        trans.setscalepivot(tNode->scalePivot);
        NodeInstances.transformable.origTransforms[index] = trans.getmatrix();
        NodeInstances.transformable.nodeTransforms[index] = trans.getmatrix();
        NodeInstances.transformable.nodeInverseTransforms[index] = Math::inverse(trans.getmatrix());
        if (tNode->parent != nullptr)
            NodeInstances.transformable.nodeParents[index] = nodeLookup[tNode->parent];
        else
        {
            NodeInstances.transformable.nodeParents[index] = UINT32_MAX;
            roots.Append(i);
        }
    }

    // Setup node states
    stateRange.allocation = RenderInstanceAllocator.Alloc(renderNodes.Size());
    n_assert2(renderNodes.IsEmpty() || stateRange.allocation.offset != Memory::RangeAllocation::OOM, "Too many model node instances, see MaxNodeInstances\n");
    stateRange.begin = (uint)stateRange.allocation.offset;
    stateRange.end = (uint)stateRange.allocation.offset + renderNodes.Size();

    if (NodeInstances.renderable.nodeStates.Size() < stateRange.end)
    {
        NodeInstances.renderable.nodeStates.Extend(stateRange.end);
        NodeInstances.renderable.nodeTransformIndex.Extend(stateRange.end);
        NodeInstances.renderable.nodeBoundingBoxes.Extend(stateRange.end);
        NodeInstances.renderable.nodeLodDistances.Extend(stateRange.end);
        NodeInstances.renderable.nodeLods.Extend(stateRange.end);
        NodeInstances.renderable.textureLods.Extend(stateRange.end);
        NodeInstances.renderable.nodeFlags.Extend(stateRange.end);
        NodeInstances.renderable.nodeMaterials.Extend(stateRange.end);
        NodeInstances.renderable.nodeMaterialTemplates.Extend(stateRange.end);
        NodeInstances.renderable.nodeTypes.Extend(stateRange.end);
        NodeInstances.renderable.nodes.Extend(stateRange.end);
        NodeInstances.renderable.nodeMeshes.Extend(stateRange.end);
        NodeInstances.renderable.nodePrimitiveGroup.Extend(stateRange.end);
        NodeInstances.renderable.nodePrimitiveGroupIndex.Extend(stateRange.end);
        NodeInstances.renderable.nodeDrawModifiers.Extend(stateRange.end); // Base 1 instance 0 offset
        NodeInstances.renderable.nodeSortId.Extend(stateRange.end);

#if NEBULA_GRAPHICS_DEBUG
        NodeInstances.renderable.nodeNames.Extend(stateRange.end);
#endif
    }
    for (SizeT i = 0; i < renderNodes.Size(); i++)
    {
        Models::PrimitiveNode* sNode = reinterpret_cast<Models::PrimitiveNode*>(renderNodes[i]);
        ModelContext::NodeInstanceState state;
        state.materialInstance = CreateMaterialInstance(sNode->material);
        state.resourceTables = sNode->resourceTables;

        // Okay, so how this basically has to work is that there are 4 different dynamic offset constant indices in the entire engine.
        // Any change of this will break this code, so consider improving this in the future by providing a way to overload the binding point
        // for dynamic offset instead of providing several, and then simply just allocate the right type of GPU buffer for that type of node
        state.instancingConstantsIndex = ::Particle::Instances::BINDING;
        state.objectConstantsIndex = ::Particle::ObjectUniforms::BINDING;
        state.skinningConstantsIndex = ::Particle::JointPalette::BINDING;
        state.particleConstantsIndex = ::Particle::ParticleEmitter::BINDING;

        state.resourceTableOffsets.Resize(4);
        state.resourceTableOffsets[state.objectConstantsIndex] = 0;
        state.resourceTableOffsets[state.instancingConstantsIndex] = 0;
        state.resourceTableOffsets[state.skinningConstantsIndex] = 0;
        state.resourceTableOffsets[state.particleConstantsIndex] = 0;

        uint index = (uint)stateRange.allocation.offset + i;

        NodeInstances.renderable.nodeStates[index] = state;
        NodeInstances.renderable.nodeTransformIndex[index] = nodeLookup[renderNodes[i]];
        NodeInstances.renderable.nodeBoundingBoxes[index] = Math::bbox();
        NodeInstances.renderable.nodeLodDistances[index] =
            sNode->useLodDistances ? Util::MakeTuple(sNode->minDistance, sNode->maxDistance) : Util::MakeTuple(FLT_MAX, FLT_MAX);
        NodeInstances.renderable.nodeLods[index] = 0.0f;
        NodeInstances.renderable.textureLods[index] = FLT_MAX;
        NodeInstances.renderable.nodeFlags[index] = Models::NodeInstanceFlags::NodeInstance_Active | Models::NodeInstanceFlags::NodeInstance_LodActive;
        NodeInstances.renderable.nodeMaterials[index] = sNode->material;
        NodeInstances.renderable.nodeMaterialTemplates[index] = MaterialGetTemplate(sNode->material);
        NodeInstances.renderable.nodeTypes[index] = sNode->GetType();
        NodeInstances.renderable.nodes[index] = sNode;
        NodeInstances.renderable.nodeMeshes[index] = sNode->GetMesh();
        NodeInstances.renderable.nodePrimitiveGroup[index] = sNode->GetPrimitiveGroup();
        NodeInstances.renderable.nodePrimitiveGroupIndex[index] = sNode->GetPrimitiveGroupIndex();
        NodeInstances.renderable.nodeDrawModifiers[index] = Util::MakeTuple(1, 0); // Base 1 instance 0 offset

        modelContextAllocator.Get<Model_NodeLookup>(cid.id).Add(sNode->GetName(), i);

        // The sort id is combined together with an index in the VisibilitySortJob to sort the node based on material, model and instance
        auto sortCode = MaterialGetSortCode(sNode->material);
        n_assert(sortCode < 0xFFF0000000000000);
        //n_assert(sNode->HashCode() < 0x000FFFFF00000000);
        uint64_t sortId = ((uint64_t)sortCode << 52) | ((uint64_t)sNode->HashCode() << 32);
        NodeInstances.renderable.nodeSortId[index] = sortId;

#if NEBULA_GRAPHICS_DEBUG
        NodeInstances.renderable.nodeNames[index] = sNode->GetName();
#endif
    }

    modelContextAllocator.Set<Model_Id>(cid.id, mid);
    modelContextAllocator.Set<Model_FinishedCallback>(cid.id, finishedCallback);
    NodeLayoutChanged();

    // add the callbacks to a lockfree queue, and dequeue and call them when it's safe
    if (finishedCallback != nullptr)
        setupCompleteQueue.Enqueue(finishedCallback);
}

//------------------------------------------------------------------------------
/**
*/
void
ModelContext::Setup(
    const Graphics::GraphicsEntityId gfxId,
    const Resources::ResourceName& name,
    const Util::StringAtom& tag, std::function<void()> finishedCallback,
    const Graphics::StageMask stageMask
)
{
    auto successCallback = [gfxId, tag, finishedCallback, stageMask](Resources::ResourceId mid)
    {
        SetupModel(gfxId, tag, finishedCallback, stageMask, mid);
    };

    Resources::CreateResource(name, tag, successCallback, successCallback);
}

//------------------------------------------------------------------------------
/**
*/
void
ModelContext::Setup(
    const Graphics::GraphicsEntityId gfxId
    , const IO::Path& path
    , const Util::StringAtom& tag
    , std::function<void()> finishedCallback
    , const Graphics::StageMask stageMask
)
{
    auto successCallback = [gfxId, tag, finishedCallback, stageMask](Resources::ResourceId mid)
    {
        SetupModel(gfxId, tag, finishedCallback, stageMask, mid);
    };

    Resources::CreateResource(path, tag, successCallback, successCallback);
}

//------------------------------------------------------------------------------
/**
*/
void
ModelContext::Setup(
    const Graphics::GraphicsEntityId id
    , const Math::mat4 transform
    , const Materials::MaterialId material
    , const CoreGraphics::MeshId mesh
    , const IndexT primitiveGroup
    , const Graphics::StageMask stageMask
    , const Util::String debugName
)
{
    const ContextEntityId cid = GetContextId(id);
    Util::Array<uint32_t>& roots = modelContextAllocator.Get<Model_NodeInstanceRoots>(cid.id);
    NodeInstanceRange& transformRange = modelContextAllocator.Get<Model_NodeInstanceTransform>(cid.id);
    NodeInstanceRange& stateRange = modelContextAllocator.Get<Model_NodeInstanceStates>(cid.id);
    modelContextAllocator.Set<Model_GraphicsEntity>(cid.id, id);
    const Util::Array<CoreGraphics::PrimitiveGroup>& groups = CoreGraphics::MeshGetPrimitiveGroups(mesh);

    // Setup transforms
    transformRange.allocation = TransformInstanceAllocator.Alloc(groups.Size());
    n_assert2(groups.IsEmpty() || transformRange.allocation.offset != Memory::RangeAllocation::OOM, "Too many model node instances, see MaxNodeInstances\n");
    transformRange.begin = (uint)transformRange.allocation.offset;
    transformRange.end = (uint)transformRange.allocation.offset + groups.Size();

    if (NodeInstances.transformable.nodeParents.Size() < transformRange.end)
    {
        NodeInstances.transformable.nodeParents.Extend(transformRange.end);
        NodeInstances.transformable.origTransforms.Extend(transformRange.end);
        NodeInstances.transformable.nodeTransforms.Extend(transformRange.end);
        NodeInstances.transformable.nodeInverseTransforms.Extend(transformRange.end);
    }

    for (SizeT i = 0; i < groups.Size(); i++)
    {
        const uint index = (uint)transformRange.allocation.offset + i;

        NodeInstances.transformable.origTransforms[index] = Math::mat4();
        NodeInstances.transformable.nodeTransforms[index] = transform;
        NodeInstances.transformable.nodeInverseTransforms[index] = Math::inverse(transform);
        NodeInstances.transformable.nodeParents[index] = UINT32_MAX;
        roots.Append(i);
    }

    // Setup node states
    stateRange.allocation = RenderInstanceAllocator.Alloc(groups.Size());
    n_assert2(groups.IsEmpty() || stateRange.allocation.offset != Memory::RangeAllocation::OOM, "Too many model node instances, see MaxNodeInstances\n");
    stateRange.begin = (uint)stateRange.allocation.offset;
    stateRange.end = (uint)stateRange.allocation.offset + groups.Size();

    NodeInstanceState state;
    state.materialInstance = CreateMaterialInstance(material);
    state.instancingConstantsIndex = ObjectsShared::Instances::BINDING;
    state.objectConstantsIndex = ObjectsShared::ObjectUniforms::BINDING;
    state.skinningConstantsIndex = ObjectsShared::JointPalette::BINDING;
    state.particleConstantsIndex = ObjectsShared::ParticleEmitter::BINDING;
    state.resourceTables = Models::ShaderStateNode::CreateResourceTables();

    state.resourceTableOffsets.Resize(4);
    state.resourceTableOffsets[state.objectConstantsIndex] = 0;
    state.resourceTableOffsets[state.instancingConstantsIndex] = 0;
    state.resourceTableOffsets[state.skinningConstantsIndex] = 0;
    state.resourceTableOffsets[state.particleConstantsIndex] = 0;

    if (NodeInstances.renderable.nodeStates.Size() < stateRange.end)
    {
        NodeInstances.renderable.nodeStates.Extend(stateRange.end);
        NodeInstances.renderable.nodeTransformIndex.Extend(stateRange.end);
        NodeInstances.renderable.nodeBoundingBoxes.Extend(stateRange.end);
        NodeInstances.renderable.nodeLodDistances.Extend(stateRange.end);
        NodeInstances.renderable.nodeLods.Extend(stateRange.end);
        NodeInstances.renderable.textureLods.Extend(stateRange.end);
        NodeInstances.renderable.nodeFlags.Extend(stateRange.end);
        NodeInstances.renderable.nodeMaterials.Extend(stateRange.end);
        NodeInstances.renderable.nodeMaterialTemplates.Extend(stateRange.end);
        NodeInstances.renderable.nodeTypes.Extend(stateRange.end);
        NodeInstances.renderable.nodes.Extend(stateRange.end);
        NodeInstances.renderable.nodeMeshes.Extend(stateRange.end);
        NodeInstances.renderable.nodePrimitiveGroup.Extend(stateRange.end);
        NodeInstances.renderable.nodePrimitiveGroupIndex.Extend(stateRange.end);
        NodeInstances.renderable.nodeDrawModifiers.Extend(stateRange.end); // Base 1 instance 0 offset
        NodeInstances.renderable.nodeSortId.Extend(stateRange.end);

#if NEBULA_GRAPHICS_DEBUG
        NodeInstances.renderable.nodeNames.Extend(stateRange.end);
#endif
    }
    for (SizeT i = 0; i < groups.Size(); i++)
    {
        uint index = (uint)stateRange.allocation.offset + i;
        
        NodeInstances.renderable.nodeStates[index] = state;
        NodeInstances.renderable.nodeTransformIndex[index] = i;
        NodeInstances.renderable.nodeBoundingBoxes[index] = Math::bbox();
        NodeInstances.renderable.nodeLodDistances[index] = Util::MakeTuple(FLT_MAX, FLT_MAX);
        NodeInstances.renderable.nodeLods[index] = 0.0f;
        NodeInstances.renderable.textureLods[index] = 1.0f;
        NodeInstances.renderable.nodeFlags[index] = Models::NodeInstanceFlags::NodeInstance_Active | Models::NodeInstanceFlags::NodeInstance_LodActive;
        NodeInstances.renderable.nodeMaterials[index] = material;
        NodeInstances.renderable.nodeMaterialTemplates[index] = MaterialGetTemplate(material);
        NodeInstances.renderable.nodeTypes[index] = Models::PrimitiveNodeType;
        NodeInstances.renderable.nodes[index] = nullptr;
        NodeInstances.renderable.nodeMeshes[index] = mesh;
        NodeInstances.renderable.nodePrimitiveGroup[index] = MeshGetPrimitiveGroup(mesh, i);
        NodeInstances.renderable.nodePrimitiveGroupIndex[index] = i;
        NodeInstances.renderable.nodeDrawModifiers[index] = Util::MakeTuple(1, 0); // Base 1 instance 0 offset
        modelContextAllocator.Get<Model_NodeLookup>(cid.id).Add(debugName, i);

#if NEBULA_GRAPHICS_DEBUG
        NodeInstances.renderable.nodeNames[index] = debugName;
#endif

    // The sort id is combined together with an index in the VisibilitySortJob to sort the node based on material, model and instance
        auto sortCode = Materials::MaterialGetSortCode(material);
        n_assert(sortCode < 0xFFF0000000000000);
        uint64_t sortId = ((uint64_t)sortCode << 52);
        NodeInstances.renderable.nodeSortId[index] = sortId;
    }

    modelContextAllocator.Set<Model_StageMask>(cid.id, stageMask);
    NodeLayoutChanged();
}

//------------------------------------------------------------------------------
/**
*/
void
ModelContext::Setup(
    const Graphics::GraphicsEntityId id
    , const Util::Array<Math::mat4>& transforms
    , const Util::Array<CoreGraphics::MeshId>& meshes
    , const Util::Array<Materials::MaterialId>& materials
    , const Util::Array<IndexT>& primitiveGroups
    , const Graphics::StageMask stageMask
    , const Util::String debugName
)
{
    const ContextEntityId cid = GetContextId(id);
    Util::Array<uint32_t>& roots = modelContextAllocator.Get<Model_NodeInstanceRoots>(cid.id);
    NodeInstanceRange& transformRange = modelContextAllocator.Get<Model_NodeInstanceTransform>(cid.id);
    NodeInstanceRange& stateRange = modelContextAllocator.Get<Model_NodeInstanceStates>(cid.id);

     // Setup transforms
    transformRange.allocation = TransformInstanceAllocator.Alloc(transforms.Size());
    n_assert2(transforms.IsEmpty() || transformRange.allocation.offset != Memory::RangeAllocation::OOM, "Too many model node instances, see MaxNodeInstances\n");
    transformRange.begin = (uint)transformRange.allocation.offset;
    transformRange.end = (uint)transformRange.allocation.offset + transforms.Size();

    if (NodeInstances.transformable.nodeParents.Size() < transformRange.end)
    {
        NodeInstances.transformable.nodeParents.Extend(transformRange.end);
        NodeInstances.transformable.origTransforms.Extend(transformRange.end);
        NodeInstances.transformable.nodeTransforms.Extend(transformRange.end);
        NodeInstances.transformable.nodeInverseTransforms.Extend(transformRange.end);
    }

    for (SizeT i = 0; i < transforms.Size(); i++)
    {
        const uint index = (uint)transformRange.allocation.offset + i;

        NodeInstances.transformable.origTransforms[index] = Math::mat4();
        NodeInstances.transformable.nodeTransforms[index] = transforms[i];
        NodeInstances.transformable.nodeInverseTransforms[index] = Math::inverse(transforms[i]);
        NodeInstances.transformable.nodeParents[index] = UINT32_MAX;
        roots.Append(i);
    }

    // Setup node states
    stateRange.allocation = RenderInstanceAllocator.Alloc(materials.Size());
    n_assert2(materials.IsEmpty() || stateRange.allocation.offset != Memory::RangeAllocation::OOM, "Too many model node instances, see MaxNodeInstances\n");
    stateRange.begin = (uint)stateRange.allocation.offset;
    stateRange.end = (uint)stateRange.allocation.offset + materials.Size();

    for (SizeT i = 0; i < materials.Size(); i++)
    {
        NodeInstanceState state;
        state.materialInstance = CreateMaterialInstance(materials[i]);
        state.instancingConstantsIndex = ObjectsShared::Instances::BINDING;
        state.objectConstantsIndex = ObjectsShared::ObjectUniforms::BINDING;
        state.skinningConstantsIndex = ObjectsShared::JointPalette::BINDING;
        state.particleConstantsIndex = ObjectsShared::ParticleEmitter::BINDING;
        state.resourceTables = Models::ShaderStateNode::CreateResourceTables();

        state.resourceTableOffsets.Resize(4);
        state.resourceTableOffsets[state.objectConstantsIndex] = 0;
        state.resourceTableOffsets[state.instancingConstantsIndex] = 0;
        state.resourceTableOffsets[state.skinningConstantsIndex] = 0;
        state.resourceTableOffsets[state.particleConstantsIndex] = 0;

        if (NodeInstances.renderable.nodeStates.Size() < stateRange.end)
        {
            NodeInstances.renderable.nodeStates.Extend(stateRange.end);
            NodeInstances.renderable.nodeTransformIndex.Extend(stateRange.end);
            NodeInstances.renderable.nodeBoundingBoxes.Extend(stateRange.end);
            NodeInstances.renderable.nodeLodDistances.Extend(stateRange.end);
            NodeInstances.renderable.nodeLods.Extend(stateRange.end);
            NodeInstances.renderable.textureLods.Extend(stateRange.end);
            NodeInstances.renderable.nodeFlags.Extend(stateRange.end);
            NodeInstances.renderable.nodeMaterials.Extend(stateRange.end);
            NodeInstances.renderable.nodeMaterialTemplates.Extend(stateRange.end);
            NodeInstances.renderable.nodeTypes.Extend(stateRange.end);
            NodeInstances.renderable.nodes.Extend(stateRange.end);
            NodeInstances.renderable.nodeMeshes.Extend(stateRange.end);
            NodeInstances.renderable.nodePrimitiveGroup.Extend(stateRange.end);
            NodeInstances.renderable.nodePrimitiveGroupIndex.Extend(stateRange.end);
            NodeInstances.renderable.nodeDrawModifiers.Extend(stateRange.end); // Base 1 instance 0 offset
            NodeInstances.renderable.nodeSortId.Extend(stateRange.end);

#if NEBULA_GRAPHICS_DEBUG
            NodeInstances.renderable.nodeNames.Extend(stateRange.end);
#endif
        }
        for (SizeT i = 0; i < materials.Size(); i++)
        {
            uint index = (uint)stateRange.allocation.offset + i;

            NodeInstances.renderable.nodeStates[index] = state;
            NodeInstances.renderable.nodeTransformIndex[index] = i;
            NodeInstances.renderable.nodeBoundingBoxes[index] = Math::bbox();
            NodeInstances.renderable.nodeLodDistances[index] = Util::MakeTuple(FLT_MAX, FLT_MAX);
            NodeInstances.renderable.nodeLods[index] = 0.0f;
            NodeInstances.renderable.textureLods[index] = 1.0f;
            NodeInstances.renderable.nodeFlags[index] = Models::NodeInstanceFlags::NodeInstance_Active | Models::NodeInstanceFlags::NodeInstance_LodActive;
            NodeInstances.renderable.nodeMaterials[index] = materials[i];
            NodeInstances.renderable.nodeMaterialTemplates[index] = MaterialGetTemplate(materials[i]);
            NodeInstances.renderable.nodeTypes[index] = Models::PrimitiveNodeType;
            NodeInstances.renderable.nodes[index] = nullptr;
            NodeInstances.renderable.nodeMeshes[index] = meshes[i];
            NodeInstances.renderable.nodePrimitiveGroup[index] = MeshGetPrimitiveGroup(meshes[i], primitiveGroups[i]);
            NodeInstances.renderable.nodePrimitiveGroupIndex[index] = primitiveGroups[i];
            NodeInstances.renderable.nodeDrawModifiers[index] = Util::MakeTuple(1, 0); // Base 1 instance 0 offset
            modelContextAllocator.Get<Model_NodeLookup>(cid.id).Add(debugName, i);

#if NEBULA_GRAPHICS_DEBUG
            NodeInstances.renderable.nodeNames[index] = debugName;
#endif

    // The sort id is combined together with an index in the VisibilitySortJob to sort the node based on material, model and instance
            auto sortCode = Materials::MaterialGetSortCode(materials[i]);
            n_assert(sortCode < 0xFFF0000000000000);
            uint64_t sortId = ((uint64_t)sortCode << 52);
            NodeInstances.renderable.nodeSortId[index] = sortId;
        }
    }

    modelContextAllocator.Set<Model_StageMask>(cid.id, stageMask);
    NodeLayoutChanged();
}

//------------------------------------------------------------------------------
/**
*/
void
ModelContext::ChangeModel(const Graphics::GraphicsEntityId gfxId, const Resources::ResourceName& name, const Util::StringAtom& tag, std::function<void()> finishedCallback)
{
    const ContextEntityId cid = GetContextId(gfxId);

    Resources::ResourceId rid = modelContextAllocator.Get<Model_Id>(cid.id);
    Graphics::StageMask mask = modelContextAllocator.Get<Model_StageMask>(cid.id);

    if (rid != InvalidResourceId) // decrement model resource
        Models::DestroyModel(rid);

    // Reset the nodes
    modelContextAllocator.Get<Model_NodeInstanceRoots>(cid.id).Clear();
    modelContextAllocator.Get<Model_NodeLookup>(cid.id).Clear();
    TransformInstanceAllocator.Dealloc(modelContextAllocator.Get<Model_NodeInstanceTransform>(cid.id).allocation);
    RenderInstanceAllocator.Dealloc(modelContextAllocator.Get<Model_NodeInstanceStates>(cid.id).allocation);
    modelContextAllocator.Get<Model_NodeInstanceTransform>(cid.id) = NodeInstanceRange{};
    modelContextAllocator.Get<Model_NodeInstanceStates>(cid.id) = NodeInstanceRange{};
    NodeLayoutChanged();

    // Currently super broken, needs to be identical to the Setup functions
    auto successCallback = [gfxId, tag, mask, finishedCallback](Resources::ResourceId mid)
    {
        SetupModel(gfxId, tag, finishedCallback, mask, mid);
    };

    Resources::ResourceId model = Resources::CreateResource(name, tag, successCallback, successCallback, { .immediate = true });
    modelContextAllocator.Set<Model_Id>(cid.id, model);
}

//------------------------------------------------------------------------------
/**
*/
void
ModelContext::ChangeMaterial(const Graphics::GraphicsEntityId id, const Materials::MaterialId material)
{
    const ContextEntityId cid = GetContextId(id);
    Util::Array<uint32_t>& roots = modelContextAllocator.Get<Model_NodeInstanceRoots>(cid.id);
    NodeInstanceRange& stateRange = modelContextAllocator.Get<Model_NodeInstanceStates>(cid.id);
    if (stateRange.begin == stateRange.end)
        return;
    uint index = (uint)stateRange.allocation.offset;

    DestroyMaterialInstance(NodeInstances.renderable.nodeStates[index].materialInstance);
    NodeInstances.renderable.nodeStates[index].materialInstance = CreateMaterialInstance(material);
    NodeInstances.renderable.nodeMaterials[index] = material;
    NodeInstances.renderable.nodeMaterialTemplates[index] = MaterialGetTemplate(material);

    auto sortCode = Materials::MaterialGetSortCode(material);
    n_assert(sortCode < 0xFFF0000000000000);
    uint64_t sortId = ((uint64_t)sortCode << 52);
    NodeInstances.renderable.nodeSortId[index] = sortId;
}

//------------------------------------------------------------------------------
/**
*/
void
ModelContext::ChangeMaterial(const Graphics::GraphicsEntityId id, IndexT node, const Materials::MaterialId material)
{
    const ContextEntityId cid = GetContextId(id);
    Util::Array<uint32_t>& roots = modelContextAllocator.Get<Model_NodeInstanceRoots>(cid.id);
    NodeInstanceRange& stateRange = modelContextAllocator.Get<Model_NodeInstanceStates>(cid.id);
    if (stateRange.begin == stateRange.end)
        return;
    uint index = (uint)stateRange.allocation.offset + node;

    DestroyMaterialInstance(NodeInstances.renderable.nodeStates[index].materialInstance);
    NodeInstances.renderable.nodeStates[index].materialInstance = CreateMaterialInstance(material);
    NodeInstances.renderable.nodeMaterials[index] = material;
    NodeInstances.renderable.nodeMaterialTemplates[index] = MaterialGetTemplate(material);

    // The bits below the sort code identify the node, keep them so a node's instances still sort together
    auto sortCode = Materials::MaterialGetSortCode(material);
    n_assert(sortCode < 0xFFF0000000000000);
    const uint64_t nodeBits = NodeInstances.renderable.nodeSortId[index] & ((1ull << 52) - 1);
    NodeInstances.renderable.nodeSortId[index] = ((uint64_t)sortCode << 52) | nodeBits;
}

#if WITH_NEBULA_EDITOR
//------------------------------------------------------------------------------
/**
*/
void
ModelContext::ChangeMaterialOnModels(const Models::ModelId mdlId, IndexT node, const Materials::MaterialId material)
{
    const Util::Array<Resources::ResourceId>& models = modelContextAllocator.GetArray<Model_Id>();
    for (IndexT i = 0; i < models.Size(); i++)
    {
        const Resources::ResourceId model = models[i];
        if (model.resourceId == mdlId.resourceId)
        {
            Util::Array<uint32_t>& roots = modelContextAllocator.Get<Model_NodeInstanceRoots>(i);
            NodeInstanceRange& stateRange = modelContextAllocator.Get<Model_NodeInstanceStates>(i);
            uint index = (uint)stateRange.allocation.offset + node;

            DestroyMaterialInstance(NodeInstances.renderable.nodeStates[index].materialInstance);
            NodeInstances.renderable.nodeStates[index].materialInstance = CreateMaterialInstance(material);
            NodeInstances.renderable.nodeMaterials[index] = material;
            NodeInstances.renderable.nodeMaterialTemplates[index] = MaterialGetTemplate(material);

            auto sortCode = Materials::MaterialGetSortCode(material);
            n_assert(sortCode < 0xFFF0000000000000);
            uint64_t sortId = ((uint64_t)sortCode << 52);
            NodeInstances.renderable.nodeSortId[index] = sortId;
        }
    }
}
#endif

//------------------------------------------------------------------------------
/**
*/
const Models::ModelId
ModelContext::GetModel(const Graphics::GraphicsEntityId id)
{
    const ContextEntityId cid = GetContextId(id);
    return modelContextAllocator.Get<Model_Id>(cid.id);
}

//------------------------------------------------------------------------------
/**
*/
const Models::ModelId
ModelContext::GetModel(const Graphics::ContextEntityId id)
{
    return modelContextAllocator.Get<Model_Id>(id.id);
}

//------------------------------------------------------------------------------
/**
*/
void
ModelContext::SetTransform(const Graphics::GraphicsEntityId id, const Math::mat4& transform)
{
    const ContextEntityId cid = GetContextId(id);
    if (cid == ContextEntityId::Invalid())
        return;

    Math::mat4& pending = modelContextAllocator.Get<Model_Transform>(cid.id);
    bool& hasPending = modelContextAllocator.Get<Model_Dirty>(cid.id);
    pending = transform;
    hasPending = true;
}

//------------------------------------------------------------------------------
/**
*/
Math::bbox
ModelContext::ComputeBoundingBox(const Graphics::GraphicsEntityId id)
{
    Math::bbox bbox;
    const ContextEntityId cid = GetContextId(id);
    Util::Array<Math::bbox> const& bboxes = GetModelRenderableBoundingBoxes();

    const Util::Array<NodeInstanceRange>& nodeInstanceStateRanges = modelContextAllocator.GetArray<Model_NodeInstanceStates>();
    const NodeInstanceRange& stateRange = nodeInstanceStateRanges[cid.id];

    bbox.begin_extend();
    for (SizeT j = stateRange.begin; j < stateRange.end; j++)
    {
        Math::bbox box = NodeInstances.renderable.nodeBoundingBoxes[j];
        bbox.extend(box);
    }
    bbox.end_extend();
    return bbox;
}

//------------------------------------------------------------------------------
/**
*/
Math::mat4
ModelContext::GetTransform(const Graphics::GraphicsEntityId id)
{
    const ContextEntityId cid = GetContextId(id);
    return modelContextAllocator.Get<Model_Transform>(cid.id);
}

//------------------------------------------------------------------------------
/**
*/
Math::mat4
ModelContext::GetTransform(const Graphics::ContextEntityId id)
{
    return modelContextAllocator.Get<Model_Transform>(id.id);
}

//------------------------------------------------------------------------------
/**
*/
void
ModelContext::SetStageMask(const Graphics::GraphicsEntityId id, const Graphics::StageMask stageMask)
{
    const ContextEntityId cid = GetContextId(id);
    modelContextAllocator.Set<Model_StageMask>(cid.id, stageMask);
    NodeLayoutChanged();
}

//------------------------------------------------------------------------------
/**
*/
bool
ModelContext::GetModelRenderableRangeAndStageMask(const Graphics::GraphicsEntityId id, NodeInstanceRange& range, Graphics::StageMask& stageMask)
{
    const ContextEntityId cid = GetContextId(id);
    if (cid == InvalidContextEntityId)
    {
        return false;
    }
    range = modelContextAllocator.Get<Model_NodeInstanceStates>(cid.id);
    stageMask = modelContextAllocator.Get<Model_StageMask>(cid.id);
    return true;
}

//------------------------------------------------------------------------------
/**
*/
int
ModelContext::GetNodeLayoutVersion()
{
    return NodeLayoutVersion;
}

//------------------------------------------------------------------------------
/**
    A model's setup can finish in a resource callback, so the counter is bumped atomically
*/
void
ModelContext::NodeLayoutChanged()
{
    Threading::Interlocked::Increment(&NodeLayoutVersion);
}

//------------------------------------------------------------------------------
/**
*/
IndexT
ModelContext::GetNodeIndex(const Graphics::GraphicsEntityId id, const Util::StringAtom& name)
{
    const ContextEntityId cid = GetContextId(id);
    const Util::Dictionary<Util::StringAtom, IndexT>& lookup = modelContextAllocator.Get<Model_NodeLookup>(cid.id);
    IndexT idx = lookup.FindIndex(name);
    n_assert(idx != InvalidIndex);
    return lookup.ValueAtIndex(idx);
}

//------------------------------------------------------------------------------
/**
*/
ModelContext::MaterialInstanceContext&
ModelContext::SetupMaterialInstanceContext(const Graphics::GraphicsEntityId id, const IndexT nodeIndex, const MaterialTemplatesGPULang::BatchGroup batch)
{
    // This is a bit hacky, but we really need to only do this once per node and batch.
    // What we do is that we get the batch index from the batch lookup map, and the variable indexes
    const ContextEntityId cid = GetContextId(id);
    const Models::NodeInstanceRange& nodes = modelContextAllocator.Get<Model_NodeInstanceStates>(cid.id);
    const IndexT node = nodes.begin + nodeIndex;
    const IndexT index = materialInstanceContexts.FindIndex(NodeInstances.renderable.nodes[node]);
    if (index == InvalidIndex)
    {
        // Lookup the batch index once
        Materials::BatchIndex batchIndex = MaterialGetBatchIndex(NodeInstances.renderable.nodeMaterials[node], batch);

        // Emplace element
        MaterialInstanceContext& ret = materialInstanceContexts.Emplace(NodeInstances.renderable.nodes[node]);
        Materials::MaterialInstanceId materialInstance = NodeInstances.renderable.nodeStates[node].materialInstance;
        ret.batch = batchIndex;
        ret.constantBufferSize = MaterialInstanceBufferSize(materialInstance, batchIndex);
        return ret;
    }
    else
    {
        return materialInstanceContexts.ValueAtIndex(index);
    }
}

//------------------------------------------------------------------------------
/**
*/
ModelContext::MaterialInstanceContext&
ModelContext::SetupMaterialInstanceContext(const Graphics::GraphicsEntityId id, const MaterialTemplatesGPULang::BatchGroup batch)
{
    return SetupMaterialInstanceContext(id, 0, batch);
}

//------------------------------------------------------------------------------
/**
*/
CoreGraphics::ConstantBufferOffset
ModelContext::AllocateInstanceConstants(const Graphics::GraphicsEntityId id, const IndexT nodeIndex, const Materials::BatchIndex batch)
{
    const ContextEntityId cid = GetContextId(id);
    const Models::NodeInstanceRange& nodes = modelContextAllocator.Get<Model_NodeInstanceStates>(cid.id);
    const IndexT node = nodes.begin + nodeIndex;
    return MaterialInstanceAllocate(NodeInstances.renderable.nodeStates[node].materialInstance, batch);
}

//------------------------------------------------------------------------------
/**
*/
CoreGraphics::ConstantBufferOffset
ModelContext::AllocateInstanceConstants(const Graphics::GraphicsEntityId id, const Materials::BatchIndex batch)
{
    return AllocateInstanceConstants(id, 0, batch);
}

//------------------------------------------------------------------------------
/**
*/
void
ModelContext::SetAlwaysVisible(const Graphics::GraphicsEntityId id)
{
    const ContextEntityId cid = GetContextId(id);
    const NodeInstanceRange& nodes = modelContextAllocator.Get<Model_NodeInstanceStates>(cid.id);
    for (IndexT i = nodes.begin; i < nodes.end; i++)
    {
        NodeInstances.renderable.nodeFlags[i] = SetBits(NodeInstances.renderable.nodeFlags[i], NodeInstanceFlags::NodeInstance_AlwaysVisible);
    }
}

//------------------------------------------------------------------------------
/**
*/
bool
ModelContext::SetNodeVisible(const Graphics::GraphicsEntityId id, const Util::StringAtom& name, const bool visible)
{
    if (!IsEntityRegistered(id))
    {
        return false;
    }
    const ContextEntityId cid = GetContextId(id);
    const Util::Dictionary<Util::StringAtom, IndexT>& lookup = modelContextAllocator.Get<Model_NodeLookup>(cid.id);
    const IndexT idx = lookup.FindIndex(name);
    if (idx == InvalidIndex)
    {
        return false;
    }
    const NodeInstanceRange& nodes = modelContextAllocator.Get<Model_NodeInstanceStates>(cid.id);
    const IndexT node = nodes.begin + lookup.ValueAtIndex(idx);
    n_assert(node < nodes.end);
    if (visible)
    {
        NodeInstances.renderable.nodeFlags[node] = SetBits(NodeInstances.renderable.nodeFlags[node], NodeInstanceFlags::NodeInstance_Active);
    }
    else
    {
        NodeInstances.renderable.nodeFlags[node] = UnsetBits(NodeInstances.renderable.nodeFlags[node], NodeInstanceFlags::NodeInstance_Active);
    }
    return true;
}

//------------------------------------------------------------------------------
/**
*/
const NodeInstanceRange&
ModelContext::GetModelTransformableRange(const Graphics::GraphicsEntityId id)
{
    const ContextEntityId cid = GetContextId(id);
    return modelContextAllocator.Get<Model_NodeInstanceTransform>(cid.id);
}

//------------------------------------------------------------------------------
/**
*/
const Util::Array<ModelContext::NodeInstanceState>&
ModelContext::GetModelRenderableStates()
{
    return ModelContext::NodeInstances.renderable.nodeStates;
}

//------------------------------------------------------------------------------
/**
*/
const Util::Array<Math::bbox>&
ModelContext::GetModelRenderableBoundingBoxes()
{
    return ModelContext::NodeInstances.renderable.nodeBoundingBoxes;
}

//------------------------------------------------------------------------------
/**
*/
const Util::Array<NodeInstanceFlags>&
ModelContext::GetModelRenderableFlags()
{
    return ModelContext::NodeInstances.renderable.nodeFlags;
}

//------------------------------------------------------------------------------
/**
*/
const ModelContext::ModelInstance::Renderable&
ModelContext::GetModelRenderables()
{
    return ModelContext::NodeInstances.renderable;
}

//------------------------------------------------------------------------------
/**
*/
const ModelContext::ModelInstance::Transformable&
ModelContext::GetModelTransformables()
{
    return ModelContext::NodeInstances.transformable;
}

//------------------------------------------------------------------------------
/**
*/
bool
ModelContext::IsLoaded(const Graphics::GraphicsEntityId id)
{
    return ModelContext::GetContextId(id) != Graphics::InvalidContextEntityId;
}

//------------------------------------------------------------------------------
/**
    Go through all models and apply their transforms
*/
void
ModelContext::UpdateTransforms(const Graphics::FrameContext& ctx)
{
    // dequeue and call all setup complete callbacks
    std::function<void()> callback;
    while (setupCompleteQueue.Dequeue(callback))
        callback();

    N_SCOPE(UpdateTransforms, Models);
    const Util::Array<NodeInstanceRange>& nodeInstanceTransformRanges = modelContextAllocator.GetArray<Model_NodeInstanceTransform>();
    const Util::Array<NodeInstanceRange>& nodeInstanceStateRanges = modelContextAllocator.GetArray<Model_NodeInstanceStates>();
    const Util::Array<Util::Array<uint32_t>>& nodeInstanceRoots = modelContextAllocator.GetArray<Model_NodeInstanceRoots>();
    const Util::Array<Graphics::StageMask>& modelStageMasks = modelContextAllocator.GetArray<Model_StageMask>();
    Util::Array<Math::bbox>& instanceBoxes = NodeInstances.renderable.nodeBoundingBoxes;
    Util::Array<Math::mat4>& pending = modelContextAllocator.GetArray<Model_Transform>();
    Util::Array<bool>& hasPending = modelContextAllocator.GetArray<Model_Dirty>();

    static Util::Array<CameraSettings> lodCameraSettings;
    static Util::Array<Math::mat4> lodCameraViewTransforms;
    static Util::Array<Graphics::StageMask> lodCameraStageMasks;
    const Util::Array<Graphics::GraphicsEntityId>& lodCameras = Graphics::CameraContext::GetLODCameras();
    lodCameraSettings.Clear();
    lodCameraSettings.Reserve(lodCameras.Size());
    lodCameraViewTransforms.Clear();
    lodCameraViewTransforms.Reserve(lodCameras.Size());
    lodCameraStageMasks.Clear();
    lodCameraStageMasks.Reserve(lodCameras.Size());
    for (auto& cam : lodCameras)
    {
        lodCameraSettings.Append(Graphics::CameraContext::GetSettings(cam));
        lodCameraViewTransforms.Append(Graphics::CameraContext::GetView(cam));
        lodCameraStageMasks.Append(Graphics::CameraContext::GetStageMask(cam));
    }

    // get the lod camera
    const Math::mat4& cameraTransform = Graphics::CameraContext::GetTransform(lodCameras[0]);

    n_assert(TransformsUpdateCounter == 0);
    TransformsUpdateCounter = 1;

    Jobs2::JobDispatch(
        [
            nodeInstanceTransformRanges = nodeInstanceTransformRanges.ConstBegin()
            , nodeInstanceRoots = nodeInstanceRoots.ConstBegin()
            , pending = pending.Begin()
            , hasPending = hasPending.Begin()
        ]
    (SizeT totalJobs, SizeT groupSize, IndexT groupIndex, SizeT invocationOffset)
    {
        N_SCOPE(ModelTransformUpdate, Graphics);
        for (IndexT i = 0; i < groupSize; i++)
        {
            IndexT index = i + invocationOffset;
            if (index >= totalJobs)
                return;

            const NodeInstanceRange& transformRange = nodeInstanceTransformRanges[index];
            const Util::Array<uint32_t>& roots = nodeInstanceRoots[index];
            if (hasPending[index] && (transformRange.begin != transformRange.end))
            {
                // The pending transform is the root of the model
                const Math::mat4 transform = pending[index];
                hasPending[index] = false;

                // Set root transform
                SizeT j;
                for (j = 0; j < roots.Size(); j++)
                    NodeInstances.transformable.nodeTransforms[transformRange.begin + roots[j]] = transform;

                // Update transforms
                for (j = transformRange.begin + 1; j < transformRange.end; j++)
                {
                    // a model made from loose meshes, like a particle effect, has a root per mesh
                    uint32_t parent = NodeInstances.transformable.nodeParents[j];
                    if (parent == UINT32_MAX)
                    {
                        continue;
                    }
                    Math::mat4 parentTransform = NodeInstances.transformable.nodeTransforms[transformRange.begin + parent];
                    Math::mat4 orig = NodeInstances.transformable.origTransforms[j];
                    NodeInstances.transformable.nodeTransforms[j] = parentTransform * orig;
                }

                // Only a moved model needs its inverses again, the constant update reads them every frame
                for (j = transformRange.begin; j < transformRange.end; j++)
                {
                    NodeInstances.transformable.nodeInverseTransforms[j] = Math::inverse(NodeInstances.transformable.nodeTransforms[j]);
                }
            }
        }
    }, nodeInstanceTransformRanges.Size(), 256, nullptr, &TransformsUpdateCounter, nullptr);

    static Threading::Interlocked::AtomicCounter lodUpdateCounter = 0;
    n_assert(lodUpdateCounter == 0);
    lodUpdateCounter = 1;

    Jobs2::JobDispatch(
        [
            nodeInstanceTransformRanges = nodeInstanceTransformRanges.ConstBegin()
            , nodeInstanceStateRanges = nodeInstanceStateRanges.ConstBegin()
            , instanceBoxes = instanceBoxes.Begin()
            , stageMasks = modelStageMasks.Begin()
            , cameraTransform
            , cameraSettings = lodCameraSettings.Begin()
            , viewTransforms = lodCameraViewTransforms.Begin()
            , cameraStageMasks = lodCameraStageMasks.Begin()
            , numCameras = lodCameraSettings.Size()
        ]
    (SizeT totalJobs, SizeT groupSize, IndexT groupIndex, SizeT invocationOffset)
    {
        N_SCOPE(ModelLodUpdate, Graphics);
        for (IndexT i = 0; i < groupSize; i++)
        {
            IndexT index = i + invocationOffset;
            if (index >= totalJobs)
                return;

            const NodeInstanceRange& stateRange = nodeInstanceStateRanges[index];
            const NodeInstanceRange& transformRange = nodeInstanceTransformRanges[index];
            const Graphics::StageMask stageMask = stageMasks[index];
            SizeT j;
            for (j = stateRange.begin; j < stateRange.end; j++)
            {
                Math::mat4 transform = NodeInstances.transformable.nodeTransforms[transformRange.begin + NodeInstances.renderable.nodeTransformIndex[j]];
                Math::bbox box = NodeInstances.renderable.nodePrimitiveGroup[j].GetBoundingBox();
                float radius = box.diagonal_size() / 2;
                box.affine_transform(transform);
                instanceBoxes[j] = box;

                Math::point center = box.center();

                float lodScale = FLT_MAX;
                for (IndexT camIndex = 0; camIndex < numCameras; camIndex++)
                {
                    // Skip cameras not in this stage
                    if ((stageMask & cameraStageMasks[camIndex]) == 0)
                        continue;

                    const Math::mat4& view = viewTransforms[camIndex];
                    const CameraSettings& settings = cameraSettings[camIndex];

                    // https://iquilezles.org/articles/sphereproj/
                    Math::vec4 centerInViewSpace = view * center;
                    float l2 = Math::dot(xyz(centerInViewSpace), xyz(centerInViewSpace));
                    float r2 = radius * radius;

                    float denom = l2 - r2;
                    float projectedArea = 0.0f;
                    if (denom <= 0.0f)
                        projectedArea = 2.0f; // (viewportWidth * viewportHeight);
                    else
                    {
                        float f_x = settings.GetFov() * (settings.GetFarHeight() * 0.5f);
                        projectedArea = PI * r2 * f_x * f_x / denom;
                        projectedArea = Math::min(2.0f, sqrt(projectedArea / PI) / (0.5f * settings.GetFarHeight()));
                    }

                    lodScale = Math::min(lodScale, log2(2.0f / projectedArea));
                }

                float textureLod = lodScale;
                if (lodScale < NodeInstances.renderable.textureLods[j])
                {
                    // Notify materials system this LOD might be used (this is a bit shitty in comparison to actually using texture sampling feedback)
                    Materials::MaterialSetLowestLod(NodeInstances.renderable.nodeMaterials[j], lodScale);
                    NodeInstances.renderable.textureLods[j] = lodScale;
                }

                Models::NodeInstanceFlags nodeFlag = NodeInstances.renderable.nodeFlags[j];
                Math::vec4 viewVector = cameraTransform.position() - transform.position();
                float viewDistance = length(viewVector);

                // Calculate if object should be culled due to LOD
                const auto& [min, max] = NodeInstances.renderable.nodeLodDistances[j];
                // The levels switch without fading, the factor dithers the node out, and over the whole range of a
                // level that would leave holes in it
                float lodFactor = 0.0f;
                if (min < FLT_MAX || max < FLT_MAX)
                {
                    if (viewDistance >= min && viewDistance < max)
                        nodeFlag = SetBits(nodeFlag, Models::NodeInstanceFlags::NodeInstance_LodActive);
                    else
                        nodeFlag = UnsetBits(nodeFlag, Models::NodeInstanceFlags::NodeInstance_LodActive);
                }
                else
                    // If not, make the lod active by default
                    nodeFlag = SetBits(nodeFlag, Models::NodeInstanceFlags::NodeInstance_LodActive);

                // A negative scale on an odd number of axes mirrors the node
                const bool mirrored = Math::dot(Math::cross(Math::xyz(transform.r[0]), Math::xyz(transform.r[1])), Math::xyz(transform.r[2])) < 0.0f;
                nodeFlag = mirrored
                    ? SetBits(nodeFlag, Models::NodeInstanceFlags::NodeInstance_Mirrored)
                    : UnsetBits(nodeFlag, Models::NodeInstanceFlags::NodeInstance_Mirrored);

                // Set the flags back
                NodeInstances.renderable.nodeFlags[j] = nodeFlag;

                // Set LOD factor for dithering and other shader effects
                NodeInstances.renderable.nodeLods[j] = lodFactor;

            }
        }
    }, nodeInstanceStateRanges.Size(), 256, { &TransformsUpdateCounter }, &lodUpdateCounter, nullptr);

    n_assert(ConstantsUpdateCounter == 0);
    ConstantsUpdateCounter = 1;

    // Create a set of default joints
    static Util::FixedArray<Math::mat4> defaultJoints(256);
    ObjectsShared::JointPalette::STRUCT joints;
    memcpy(&joints, defaultJoints.Begin(), sizeof(ObjectsShared::JointPalette::STRUCT));
    uint defaultJointsOffset = CoreGraphics::SetConstants(joints, CoreGraphics::GraphicsQueueType);

    Jobs2::JobDispatch(
        [
            nodeInstanceTransformRanges = nodeInstanceTransformRanges.ConstBegin()
            , nodeInstanceStateRanges = nodeInstanceStateRanges.ConstBegin()
            , defaultJointsOffset
        ]
    (SizeT totalJobs, SizeT groupSize, IndexT groupIndex, SizeT invocationOffset)
    {
        N_SCOPE(ModelConstantUpdate, Graphics);
        for (IndexT i = 0; i < groupSize; i++)
        {
            IndexT index = i + invocationOffset;
            if (index >= totalJobs)
                return;

            const NodeInstanceRange& stateRange = nodeInstanceStateRanges[index];
            const NodeInstanceRange& transformRange = nodeInstanceTransformRanges[index];
            SizeT j;
            for (j = stateRange.begin; j < stateRange.end; j++)
            {
                // A level of detail that isn't shown this frame isn't drawn, visibility waits for this job and drops it.
                // Its constants would only fill the frame's constant memory
                if (!AllBits(NodeInstances.renderable.nodeFlags[j], Models::NodeInstanceFlags::NodeInstance_LodActive))
                {
                    continue;
                }

                const uint32_t transformIndex = transformRange.begin + NodeInstances.renderable.nodeTransformIndex[j];

                // Allocate object constants
                ObjectsShared::ObjectUniforms::STRUCT block;
                NodeInstances.transformable.nodeTransforms[transformIndex].store(&block.Model[0][0]);
                NodeInstances.transformable.nodeInverseTransforms[transformIndex].store(&block.InvModel[0][0]);
                block.DitherFactor = NodeInstances.renderable.nodeLods[j];
                block.ObjectId = j;

                uint offset = CoreGraphics::SetConstants(block, CoreGraphics::GraphicsQueueType);
                NodeInstances.renderable.nodeStates[j].resourceTableOffsets[NodeInstances.renderable.nodeStates[j].objectConstantsIndex] = offset;

                // The joint palette is in this frame's constant memory, so the offset has to be set every frame. Without it,
                // a skinned model with no character, or one whose skeleton hasn't loaded, reads its joints from whatever
                // this frame put at the old offset. The character jobs run after this job and set the animated palettes
                if (NodeInstances.renderable.nodeStates[j].skinningConstantsIndex != InvalidIndex)
                {
                    NodeInstances.renderable.nodeStates[j].resourceTableOffsets[NodeInstances.renderable.nodeStates[j].skinningConstantsIndex] = defaultJointsOffset;
                }
            }
        }
    }, nodeInstanceStateRanges.Size(), 256, { &lodUpdateCounter }, &ConstantsUpdateCounter, &ModelContext::completionEvent);
}

//------------------------------------------------------------------------------
/**
*/
void
ModelContext::WaitForWork(const Graphics::FrameContext& ctx)
{
    N_SCOPE(WaitForModels, Graphics);
    ModelContext::completionEvent.Wait();
}

//------------------------------------------------------------------------------
/**
*/
void
ModelContext::OnRenderDebug(uint32_t flags)
{
    //const Util::Array<ModelInstanceId>& instances = modelContextAllocator.GetArray<Model_InstanceId>();
    //Util::Array<Math::bbox>& instanceBoxes = Models::modelPool->modelInstanceAllocator.GetArray<StreamModelCache::InstanceBoundingBox>();
    //const Util::Array<Math::mat4>& transforms = Models::modelPool->modelInstanceAllocator.GetArray<StreamModelCache::InstanceTransform>();
    //const Util::Array<Math::bbox>& modelBoxes = Models::modelPool->modelAllocator.GetArray<Model_Id>();
    //
    //Math::vec4 white(1.0f, 1.0f, 1.0f, 1.0f);
    //int i, n;
    //for (i = 0,n = instances.Size(); i<n ; i++)
    //{
    //    const ModelInstanceId& instance = instances[i];
    //    if (instance == ModelInstanceId::Invalid()) continue;
    //    CoreGraphics::RenderShape shape;
    //    shape.SetupSimpleShape(CoreGraphics::RenderShape::Box, CoreGraphics::RenderShape::RenderFlag(CoreGraphics::RenderShape::CheckDepth | CoreGraphics::RenderShape::Wireframe), transforms[instance.instance] * instanceBoxes[instance.instance].to_mat4(), white);
    //    CoreGraphics::ShapeRenderer::Instance()->AddShape(shape);
    //}
}

} // namespace Models
