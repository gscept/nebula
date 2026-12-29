//------------------------------------------------------------------------------
//  visobservercontext.cc
//  (C) 2018-2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------

#include "visibilitycontext.h"
#include "graphics/graphicsserver.h"

#include "graphics/cameracontext.h"
#include "graphics/globalconstants.h"
#include "particles/particlecontext.h"
#include "lighting/lightcontext.h"
#include "lighting/lightprobecontext.h"
#include "models/modelcontext.h"
#include "particles/particlecontext.h"
#include "characters/charactercontext.h"

#include "systems/boxsystem.h"
#include "systems/octreesystem.h"
#include "systems/portalsystem.h"
#include "systems/quadtreesystem.h"
#include "systems/bruteforcesystem.h"

#include "profiling/profiling.h"

#include "util/randomnumbertable.h"

#include "jobs2/jobs2.h"

#ifndef PUBLIC_BUILD
#include "imgui.h"
#endif

namespace Visibility
{

ObserverContext::ObserverAllocator ObserverContext::observerAllocator;
ObservableContext::ObservableAllocator ObservableContext::observableAllocator;
int ObservableContext::layoutVersion = 0;

Util::Array<VisibilitySystem*> ObserverContext::systems;

static Util::Queue<Threading::Event*> waitEvents;

__ImplementContext(ObserverContext, ObserverContext::observerAllocator)

struct ObservableGlobalState
{
    /// This array keeps track of all observables registered 
    ObserverContext::VisibilityResultArray visibilityResults;
} ObservableState;

//------------------------------------------------------------------------------
/**
    Set the size of a visibility result array. The entries are refilled with Outside at the start of
    every visibility pass, so only the size has to follow the observables, not the values. The
    capacity grows by at least the current capacity, because a level registers its models one at a
    time and an exact fit would reallocate the whole array on every one of them.
*/
static void
ResizeVisibilityResults(Util::Array<Math::ClipStatus::Type>& results, SizeT size)
{
    if (size > results.Capacity())
    {
        results.Reserve(Math::max(size - results.Size(), results.Capacity()));
    }
    results.Resize(size, Math::ClipStatus::Outside);
}

//------------------------------------------------------------------------------
/**
*/
void
ObserverContext::Setup(const Graphics::GraphicsEntityId id, VisibilityEntityType entityType, Graphics::StageMask stageMask, bool isOrtho)
{
    const Graphics::ContextEntityId cid = GetContextId(id);
    observerAllocator.Set<Observer_EntityType>(cid.id, entityType);
    observerAllocator.Set<Observer_EntityId>(cid.id, id);
    observerAllocator.Set<Observer_IsOrtho>(cid.id, isOrtho);
    observerAllocator.Set<Observer_StageMask>(cid.id, stageMask);
    observerAllocator.Set<Observer_ResultArray>(cid.id, ObservableState.visibilityResults); // Copy global list of all observables
}

//------------------------------------------------------------------------------
/**
*/
void
ObserverContext::RunVisibilityTests(const Graphics::FrameContext& ctx)
{
    N_SCOPE(RunVisibilityTests, Visibility);

    const Models::ModelContext::ModelInstance::Renderable& NodeInstances = Models::ModelContext::GetModelRenderables();

    const Util::Array<bool>& observerIsOrthogonal = observerAllocator.GetArray<Observer_IsOrtho>();
    const Util::Array<Graphics::StageMask>& observerStageMasks = observerAllocator.GetArray<Observer_StageMask>();
    const Util::Array<Graphics::GraphicsEntityId>& observerIds = observerAllocator.GetArray<Observer_EntityId>();
    const Util::Array<VisibilityEntityType>& observerTypes = observerAllocator.GetArray<Observer_EntityType>();
    Util::Array<VisibilityResultArray>& observerResults = observerAllocator.GetArray<Observer_ResultArray>();

    static Util::Array<Math::mat4> observerTransforms;
    observerTransforms.Reset();
    observerTransforms.Resize(observerAllocator.Size());

    // Copied, the views write theirs for the next frame while the visibility jobs still read these
    static Util::Array<Util::Array<Math::mat4>> additionalTransforms;
    additionalTransforms.Resize(observerAllocator.Size());
    for (Util::Array<Math::mat4>& transforms : additionalTransforms)
    {
        transforms.Reset();
    }

    IndexT i;
    for (i = 0; i < observerIds.Size(); i++)
    {
        const Graphics::GraphicsEntityId id = observerIds[i];
        const VisibilityEntityType type = observerTypes[i];

        if (id == Graphics::GraphicsEntityId::Invalid())
            continue;

        switch (type)
        {
        case Camera:
            observerTransforms[i] = Graphics::CameraContext::GetViewProjection(id);
            break;
        case Light:
        {
            observerTransforms[i] = Lighting::LightContext::GetObserverTransform(id);

            // the last one is the observer transform
            const Util::Array<Math::mat4>& viewTransforms = Lighting::LightContext::GetObserverViewTransforms(id);
            for (IndexT j = 0; j < viewTransforms.Size() - 1; j++)
            {
                additionalTransforms[i].Append(viewTransforms[j]);
            }
            break;
        }
        case LightProbe:
            observerTransforms[i] = Graphics::LightProbeContext::GetTransform(id);
            break;
        default: n_error("unhandled enum"); break;
        }
    }

    // reset all lists to that all entities are visible
    for (i = 0; i < observerAllocator.Size(); i++)
    {
        VisibilityDrawList& visibilities = observerAllocator.Get<Observer_DrawList>(i);
        observerResults[i].Fill(0, observerResults[i].Size(), Math::ClipStatus::Type::Outside);
        visibilities.visibilityTable.Clear();
        visibilities.drawPackets.Clear();
        visibilities.nodes.Clear();
    }

    // prepare visibility systems
    if (observerTransforms.Size() > 0)
    {
        for (i = 0; i < ObserverContext::systems.Size(); i++)
        {
            VisibilitySystem* sys = ObserverContext::systems[i];
            sys->PrepareObservers(observerTransforms.Begin(), additionalTransforms.Begin(), observerIsOrthogonal.Begin(), observerStageMasks.Begin(), observerResults.Begin(), observerTransforms.Size());
        }
    }

    // setup observerable entities
    const Util::Array<Graphics::GraphicsEntityId>& ids = ObservableContext::observableAllocator.GetArray<ObservableContext::Observable_EntityId>();
    // The node list only changes when observables come or go, or a model gets a new node range or
    // stage. A level of tens of thousands of models would otherwise look up every entity, every frame
    static Util::Array<uint32_t> nodes;
    static Util::Array<Graphics::StageMask> stageMasks;
    static int nodesModelVersion = -1;
    static int nodesObservableVersion = -1;
    const int modelVersion = Models::ModelContext::GetNodeLayoutVersion();
    const bool rebuildNodes = nodesModelVersion != modelVersion
        || nodesObservableVersion != ObservableContext::layoutVersion
        || nodes.Size() != observerResults[0].Size();

    static Threading::Interlocked::AtomicCounter idCounter = 0;
    idCounter = 0;
    if (rebuildNodes)
    {
        nodesModelVersion = modelVersion;
        nodesObservableVersion = ObservableContext::layoutVersion;
        nodes.Reset();
        nodes.Resize(observerResults[0].Size());
        stageMasks.Reset();
        stageMasks.Resize(observerResults[0].Size());
    }

    if (rebuildNodes && nodes.Size() > 0)
    {
        idCounter = 1;
        Threading::Interlocked::AtomicCounter counter = 0;

        // Run job to collect model node ids
        Jobs2::JobDispatch(
            [
                idData = ids.Begin()
                , nodeData = nodes.Begin()
                , stageMaskData = stageMasks.Begin()
                , numSlots = (uint)nodes.Size()
                , counter
            ]
        (SizeT totalJobs, SizeT groupSize, IndexT groupIndex, SizeT invocationOffset) mutable
        {
            N_SCOPE(VisibilityIdCollectJob, Graphics);
            for (IndexT i = 0; i < groupSize; i++)
            {
                // Get item index
                IndexT index = i + invocationOffset;
                if (index >= totalJobs)
                    return;

                // Get node range and update ids buffer
                const Graphics::GraphicsEntityId gid = idData[index];
                if (gid == Graphics::InvalidGraphicsEntityId)
                    continue;

                Models::NodeInstanceRange range;
                Graphics::StageMask stage;
                if (!Models::ModelContext::GetModelRenderableRangeAndStageMask(gid, range, stage))
                    continue;

                const uint numNodes = range.end - range.begin;
                uint offset = counter.Add(numNodes);

                // A model whose range changed after it was registered as an observable has more nodes
                // than the list was sized for
                if (offset + numNodes > numSlots)
                    continue;
                for (IndexT j = range.begin; j < range.end; j++)
                {
                    stageMaskData[offset] = stage;
                    nodeData[offset] = j;
                    offset++;
                }
            }
        }, ids.Size(), 1024, {}, &idCounter, nullptr);
    }

    if (nodes.Size() > 0)
    {
        for (i = 0; i < ObserverContext::systems.Size(); i++)
        {
            VisibilitySystem* sys = ObserverContext::systems[i];
            sys->PrepareEntities(NodeInstances.nodeBoundingBoxes.Begin(), nodes.Begin(), stageMasks.Begin(), ids.Begin(), reinterpret_cast<uint32_t*>(NodeInstances.nodeFlags.Begin()), nodes.Size());
        }
    }

    // run all visibility systems
    const Threading::Interlocked::AtomicCounter* prevSystemCounters = nullptr;
    if ((observerTransforms.Size() > 0) && (NodeInstances.nodeBoundingBoxes.Size() > 0))
    {
        for (i = 0; i < ObserverContext::systems.Size(); i++)
        {
            VisibilitySystem* sys = ObserverContext::systems[i];

            // Wait for transforms and bounding box updates to finish before we do the visibility testing
            sys->Run(prevSystemCounters, { &idCounter, &Particles::ParticleContext::ConstantUpdateCounter, &Models::ModelContext::TransformsUpdateCounter });
            prevSystemCounters = sys->GetCompletionCounters();
        }
    }

    static Threading::Interlocked::AtomicCounter completionCounter = 0;
    completionCounter = observerResults.Size();
    Threading::Event* finishedEvent = nullptr;

    if (NodeInstances.nodeStates.Size() > 0)
        finishedEvent = new Threading::Event;

    for (i = 0; i < observerResults.Size(); i++)
    {
        // early abort empty visibility queries
        if (NodeInstances.nodeStates.Size() == 0)
        {
            continue;
        }

        const VisibilityResultArray& results = observerResults[i];
        VisibilityDrawList& visibilities = observerAllocator.Get<Observer_DrawList>(i);
        Memory::ArenaAllocator<1024>& allocator = observerAllocator.Get<Observer_DrawListAllocator>(i);
        Util::FixedArray<uint64_t>& indexBuffer = observerAllocator.Get<Observer_IndexBuffer>(i);

        indexBuffer.Resize(nodes.Size());
        // Before we create our draws, we have to wait for the constants to be allocated first
        // For particles, that's done before visibility so we can omit it here
        Util::FixedArray<const Threading::Interlocked::AtomicCounter*, true> waitCounters =
        {
            &prevSystemCounters[i],
            &Models::ModelContext::ConstantsUpdateCounter,
            &Characters::CharacterContext::ConstantUpdateCounter,
        };

        Jobs2::JobDispatch(
            [
                statuses = results.ConstBegin()
                , ids = nodes.ConstBegin()
                , drawList = &visibilities
                , allocator = &allocator
                , renderables = &NodeInstances
                , &indexBuffer
                , numObjects = (uint32_t)Models::ModelContext::NumFrameObjects
            ]
        (SizeT totalJobs, SizeT groupSize, IndexT groupIndex, SizeT invocationOffset)
        {
            N_SCOPE(VisibilitySortJob, Graphics);
            allocator->Release();

            // calculate amount of models
            uint32_t numNodeInstances = totalJobs;

            if (numNodeInstances == 0)
                return;

            // Keep the nodes that are inside the view, active and at the level of detail for the distance, in one pass.
            // The node indices are below MaxNodeInstances, so they fit the 32 bits the sort id leaves for them
            uint32_t visibleCounter = 0;
            for (uint32_t i = 0; i < numNodeInstances; i++)
            {
                if (statuses[i] == Math::ClipStatus::Outside)
                    continue;

                const uint32_t index = ids[i];
                if (index >= numObjects)
                    continue;
                const Models::NodeInstanceFlags flags = renderables->nodeFlags[index];
                if (!AllBits(flags, Models::NodeInstanceFlags::NodeInstance_Active | Models::NodeInstanceFlags::NodeInstance_LodActive))
                    continue;

                // Set the node visible flag (use this to figure out if a node is seen by __any__ observer)
                renderables->nodeFlags[index] = SetBits(flags, Models::NodeInstanceFlags::NodeInstance_Visible);

                // Get sort id and combine with index to get full sort id. Mirrored nodes need a draw of their own,
                // the bit above the index puts them behind the others that draw the same
                const uint64_t mirroredBit = AllBits(flags, Models::NodeInstanceFlags::NodeInstance_Mirrored) ? 0x80000000ull : 0ull;
                indexBuffer[visibleCounter++] = renderables->nodeSortId[index] | mirroredBit | index;
            }

            if (visibleCounter == 0)
                return; // early out

            // sort the index buffer
            std::qsort(indexBuffer.Begin(), visibleCounter, sizeof(uint64_t), [](const void* a, const void* b)
            {
                uint64_t arg1 = *static_cast<const uint64_t*>(a);
                uint64_t arg2 = *static_cast<const uint64_t*>(b);
                return (arg1 > arg2) - (arg1 < arg2);
            });

            // Now resolve the indexbuffer into draw commands
            uint32_t numDraws = 0;
            drawList->nodes.Resize(visibleCounter);
            const IndexT bufferedFrameIndex = CoreGraphics::GetBufferedFrameIndex();

            // Allocate single command which we can
            ObserverContext::VisibilityBatchCommand* cmd = nullptr;
            CoreGraphics::MeshId mesh = CoreGraphics::InvalidMeshId;
            Materials::MaterialId mat = Materials::InvalidMaterialId;
            const MaterialTemplatesGPULang::Entry* currentMaterialType = nullptr;
            bool materialHasInstanceConstants = false;
            bool canExtendDraw = false;
            IndexT primitiveGroup = InvalidIndex;
            bool mirrored = false;

            for (uint32_t i = 0; i < visibleCounter; i++)
            {
                uint32_t index = indexBuffer[i] & 0x000000007FFFFFFF;
                drawList->nodes[i] = index;

                // If new material, add a new entry into the lookup table
                auto otherMaterialType = renderables->nodeMaterialTemplates[index];
                if (currentMaterialType != otherMaterialType)
                {
                    // Add new draw command and get reference to it
                    cmd = &drawList->visibilityTable.Emplace(otherMaterialType);

                    // Setup initial state for command
                    cmd->packetOffset = numDraws;
                    cmd->numDrawPackets = 0;

                    mesh = CoreGraphics::InvalidMeshId;
                    currentMaterialType = otherMaterialType;

                    materialHasInstanceConstants = false;
                    for (const auto& pass : currentMaterialType->passes)
                    {
                        materialHasInstanceConstants |= CoreGraphics::ShaderHasResourceTable(pass.Value()->shader, NEBULA_INSTANCE_GROUP);
                    }
                }
                n_assert(cmd != nullptr);

                // If a new node (resource), add a model apply command
                auto otherMesh = renderables->nodeMeshes[index];
                auto otherMat = renderables->nodeMaterials[index];
                if (mesh != otherMesh || mat != otherMat)
                {
                    ObserverContext::VisibilityModelCommand& batchCmd = cmd->models.Emplace();

                    // The offset of the command corresponds to where in the VisibilityBatchCommand batch the model should be applied
                    batchCmd.offset = cmd->packetOffset + cmd->numDrawPackets;
                    batchCmd.mesh = otherMesh;
                    batchCmd.material = otherMat;

#if NEBULA_GRAPHICS_DEBUG
                    batchCmd.nodeName = renderables->nodeNames[index];
#endif
                    mesh = otherMesh;
                    mat = otherMat;
                    canExtendDraw = false;
                }

                // Nodes that draw the same with nothing bound for each of them are instances of one draw
                const IndexT otherPrimitiveGroup = renderables->nodePrimitiveGroupIndex[index];
                const bool customInstances = AllBits(renderables->nodeFlags[index], Models::NodeInstanceFlags::NodeInstance_CustomInstances);
                const bool canInstance = !materialHasInstanceConstants
                    && !customInstances
                    && renderables->nodeTypes[index] != Models::CharacterSkinNodeType;
                // custom instances have transforms of their own
                const bool otherMirrored = !customInstances && AllBits(renderables->nodeFlags[index], Models::NodeInstanceFlags::NodeInstance_Mirrored);
                if (canInstance && canExtendDraw && primitiveGroup == otherPrimitiveGroup && mirrored == otherMirrored)
                {
                    cmd->draws.Back().numInstances++;
                    continue;
                }
                canExtendDraw = canInstance;
                primitiveGroup = otherPrimitiveGroup;
                mirrored = otherMirrored;

                ObserverContext::VisibilityDrawCommand& drawCmd = cmd->draws.Emplace();
                drawCmd.primitiveGroup = renderables->nodePrimitiveGroup[index];
                drawCmd.offset = cmd->packetOffset + cmd->numDrawPackets;
                drawCmd.numInstances = customInstances ? Util::Get<0>(renderables->nodeDrawModifiers[index]) : 1;
                drawCmd.baseInstance = customInstances ? Util::Get<1>(renderables->nodeDrawModifiers[index]) : i;
                drawCmd.customInstances = customInstances;
                drawCmd.mirrored = mirrored;

                // allocate memory for draw packet
                void* mem = allocator->Alloc(sizeof(Models::ShaderStateNode::DrawPacket));

                // update packet and add to list
                Models::ShaderStateNode::DrawPacket* packet = reinterpret_cast<Models::ShaderStateNode::DrawPacket*>(mem);
                packet->numOffsets = renderables->nodeStates[index].resourceTableOffsets.Size();
                packet->table = renderables->nodeStates[index].resourceTables[bufferedFrameIndex];
                packet->materialInstance = renderables->nodeStates[index].materialInstance;
                memcpy(packet->offsets, renderables->nodeStates[index].resourceTableOffsets.Begin(), renderables->nodeStates[index].resourceTableOffsets.ByteSize());
                packet->slot = NEBULA_DYNAMIC_OFFSET_GROUP;
                drawList->drawPackets.Append(packet);
                cmd->numDrawPackets++;
                numDraws++;
            }
        }, nodes.Size(), waitCounters, &completionCounter, finishedEvent);
    }

    if (finishedEvent != nullptr)
        waitEvents.Enqueue(finishedEvent);
}

//------------------------------------------------------------------------------
/**
*/
void
ObserverContext::GenerateDrawLists(const Graphics::FrameContext& ctx)
{
    N_SCOPE(GenerateDrawLists, Visibility);
}

//------------------------------------------------------------------------------
/**
*/
void
ObserverContext::Create()
{
    __CreateContext();
#ifndef PUBLIC_BUILD
    __bundle.OnRenderDebug = ObserverContext::OnRenderDebug;
#endif

    Graphics::GraphicsServer::Instance()->RegisterGraphicsContext(&__bundle, &__state);
    __CreateContext();
}

//------------------------------------------------------------------------------
/**
*/
void
ObserverContext::Discard()
{
    for (int i = 0; i < ObserverContext::systems.Size(); i++)
    {
        delete ObserverContext::systems[i];
    }

    ObserverContext::systems.Clear();
    Graphics::GraphicsServer::Instance()->UnregisterGraphicsContext(&__bundle);
}

//------------------------------------------------------------------------------
/**
*/
VisibilitySystem*
ObserverContext::CreateBoxSystem(const BoxSystemLoadInfo& info)
{
    BoxSystem* system = new BoxSystem;
    system->Setup(info);
    ObserverContext::systems.Append(system);
    return system;
}

//------------------------------------------------------------------------------
/**
*/
VisibilitySystem*
ObserverContext::CreatePortalSystem(const PortalSystemLoadInfo& info)
{
    PortalSystem* system = new PortalSystem;
    system->Setup(info);
    ObserverContext::systems.Append(system);
    return system;
}

//------------------------------------------------------------------------------
/**
*/
VisibilitySystem*
ObserverContext::CreateOctreeSystem(const OctreeSystemLoadInfo& info)
{
    OctreeSystem* system = new OctreeSystem;
    system->Setup(info);
    ObserverContext::systems.Append(system);
    return system;
}

//------------------------------------------------------------------------------
/**
*/
VisibilitySystem*
ObserverContext::CreateQuadtreeSystem(const QuadtreeSystemLoadInfo & info)
{
    QuadtreeSystem* system = new QuadtreeSystem;
    system->Setup(info);
    ObserverContext::systems.Append(system);
    return system;
}

//------------------------------------------------------------------------------
/**
*/
VisibilitySystem*
ObserverContext::CreateBruteforceSystem(const BruteforceSystemLoadInfo& info)
{
    BruteforceSystem* system = new BruteforceSystem;
    system->Setup(info);
    ObserverContext::systems.Append(system);
    return system;
}

//------------------------------------------------------------------------------
/**
*/
void
ObserverContext::WaitForVisibility(const Graphics::FrameContext& ctx)
{
    while (waitEvents.Size() > 0)
    {
        auto ev = waitEvents.Dequeue();
        ev->Wait();
        delete ev;
    }

    // Put the nodes of all draw lists behind each other in the buffer the draws take their objects from
    uint32_t numInstances = 0;
    Util::Array<VisibilityDrawList>& drawLists = observerAllocator.GetArray<Observer_DrawList>();
    for (VisibilityDrawList& drawList : drawLists)
    {
        drawList.instanceOffset = numInstances;
        numInstances += drawList.nodes.Size();
    }
    n_assert2(numInstances <= 1u << Shared::OBJECT_INSTANCE_BITS, "Too many visible nodes, see OBJECT_INSTANCE_BITS\n");

    if (numInstances > 0)
    {
        uint32_t* instances = (uint32_t*)Graphics::FrameStorageBufferMap(Graphics::FrameStorageBuffer::ObjectInstances, numInstances * sizeof(uint32_t));
        for (const VisibilityDrawList& drawList : drawLists)
        {
            memcpy(instances + drawList.instanceOffset, drawList.nodes.Begin(), drawList.nodes.ByteSize());
        }
        Graphics::FrameStorageBufferFlush(Graphics::FrameStorageBuffer::ObjectInstances);
    }
}

#ifndef PUBLIC_BUILD
//------------------------------------------------------------------------------
/**
*/
void
ObserverContext::OnRenderDebug(uint32_t flags)
{
    while (waitEvents.Size() > 0)
    {
        auto ev = waitEvents.Dequeue();
        ev->Wait();
        delete ev;
    }

    static int visIndex = 0;
    static int atomIndex = 0;
    static bool singleAtomMode = false;

    const auto& nodeBoundingBoxes = Models::ModelContext::GetModelRenderables().nodeBoundingBoxes;
    auto const& foo = observerAllocator.GetArray<Observer_DrawList>();
    if (singleAtomMode)
    {
        if (!foo[visIndex].nodes.IsEmpty())
        {
            atomIndex = Math::clamp(atomIndex, 0, foo[visIndex].nodes.Size() - 1);
            auto const& a = foo[visIndex].nodes[atomIndex];
            CoreGraphics::RenderShape shape;
            Math::vec4 color = {
                    Util::RandomNumberTable::Rand(a),
                    Util::RandomNumberTable::Rand(a + 1),
                    Util::RandomNumberTable::Rand(a + 2),
                    1
            };
            shape.SetupSimpleShape(CoreGraphics::RenderShape::Box, CoreGraphics::RenderShape::RenderFlag(CoreGraphics::RenderShape::CheckDepth | CoreGraphics::RenderShape::Wireframe), color, nodeBoundingBoxes[a].to_mat4());
            CoreGraphics::ShapeRenderer::Instance()->AddShape(shape);
        }
    }
    else
    {
        for (auto const& a : foo[visIndex].nodes)
        {
            CoreGraphics::RenderShape shape;
            Math::vec4 color = {
                Util::RandomNumberTable::Rand(a),
                Util::RandomNumberTable::Rand(a + 1),
                Util::RandomNumberTable::Rand(a + 2),
                1
            };
            shape.SetupSimpleShape(CoreGraphics::RenderShape::Box, CoreGraphics::RenderShape::RenderFlag(CoreGraphics::RenderShape::CheckDepth | CoreGraphics::RenderShape::Wireframe), color, nodeBoundingBoxes[a].to_mat4());
            CoreGraphics::ShapeRenderer::Instance()->AddShape(shape);
        }
    }

    Util::Array<VisibilityResultArray>& vis = observerAllocator.GetArray<Observer_ResultArray>();
    Util::FixedArray<SizeT> insideCounters(vis.Size(), 0);
    Util::FixedArray<SizeT> clippedCounters(vis.Size(), 0);
    Util::FixedArray<SizeT> totalCounters(vis.Size(), 0);
    for (IndexT i = 0; i < vis.Size(); i++)
    {
        auto res = vis[i];
        for (IndexT j = 0; j < res.Size(); j++)
            switch (res[j])
            {
            case Math::ClipStatus::Inside:
                insideCounters[i]++;
                totalCounters[i]++;
                break;
            case Math::ClipStatus::Clipped:
                clippedCounters[i]++;
                totalCounters[i]++;
                break;
            default:
                break;
            }
    }
    if (ImGui::Begin("Visibility"))
    {
        ImGui::Checkbox("Single atom mode", &singleAtomMode);
        if (singleAtomMode)
        {
            ImGui::SliderInt("AtomIndex", &atomIndex, 0, (int)foo[visIndex].nodes.Size() - 1);
        }
        ImGui::SliderInt("visIndex", &visIndex, 0, (int)foo.size() - 1);
        for (IndexT i = 0; i < vis.Size(); i++)
        {
            ImGui::Text("Entities visible for observer %d: %d (inside [%d], clipped [%d])", i, totalCounters[i], insideCounters[i], clippedCounters[i]);
        }
    }
    ImGui::End();
}
#endif

//------------------------------------------------------------------------------
/**
*/
const ObserverContext::VisibilityDrawList*
ObserverContext::GetVisibilityDrawList(const Graphics::GraphicsEntityId id)
{
    const Graphics::ContextEntityId cid = ObserverContext::GetContextId(id);
    if (cid == Graphics::InvalidContextEntityId)
        return nullptr;
    else
        return &observerAllocator.Get<Observer_DrawList>(cid.id);
}

//------------------------------------------------------------------------------
/**
    Only valid between WaitForVisibility and the next RunVisibilityTests, the jobs write the lists in between.
*/
SizeT
ObserverContext::GetStatistics(Util::Array<SizeT>& visibleNodes)
{
    visibleNodes.Clear();
    const Util::Array<VisibilityDrawList>& drawLists = observerAllocator.GetArray<Observer_DrawList>();
    for (const VisibilityDrawList& drawList : drawLists)
    {
        visibleNodes.Append(drawList.nodes.Size());
    }
    return ObservableState.visibilityResults.Size();
}

//------------------------------------------------------------------------------
/**
*/
Graphics::ContextEntityId
ObserverContext::Alloc()
{
    return observerAllocator.Alloc();
}

//------------------------------------------------------------------------------
/**
*/
void
ObserverContext::Dealloc(Graphics::ContextEntityId id)
{
    VisibilityDrawList& draws = observerAllocator.Get<Observer_DrawList>(id.id);
    draws.visibilityTable.Clear();
    draws.drawPackets.Clear();
    draws.nodes.Clear();
    observerAllocator.Dealloc(id.id);
}

__ImplementContext(ObservableContext, ObservableContext::observableAllocator);

//------------------------------------------------------------------------------
/**
*/
void
ObservableContext::Setup(const Graphics::GraphicsEntityId id, VisibilityEntityType entityType)
{
    const Graphics::ContextEntityId cid = ObservableContext::GetContextId(id);
    observableAllocator.Set<Observable_EntityId>(cid.id, id);
    layoutVersion++;

    if (entityType == Model || entityType == Particle)
    {
        // Get node instance ranges
        const Models::NodeInstanceRange& nodeInstanceRange = Models::ModelContext::GetModelRenderableRange(id);

        // Create new node range to remember where in the visibility context this model belongs
        SizeT numNodes = nodeInstanceRange.end - nodeInstanceRange.begin;
        observableAllocator.Set<Observable_NumNodes>(cid.id, numNodes);

        // Update global registry of observables
        const SizeT size = ObservableState.visibilityResults.Size() + numNodes;
        ResizeVisibilityResults(ObservableState.visibilityResults, size);

        // Then grow every observer's results by the same nodes. A copy of the whole registry here
        // made registering a level quadratic in its node count
        const Util::Array<ObserverContext::VisibilityResultArray>& visAllocators = ObserverContext::observerAllocator.GetArray<ObserverContext::Observer_ResultArray>();
        for (IndexT i = 0; i < visAllocators.Size(); i++)
        {
            ResizeVisibilityResults(visAllocators[i], size);
        }
    }
}

//------------------------------------------------------------------------------
/**
*/
void
ObservableContext::Create()
{
    __CreateContext();
    Graphics::GraphicsServer::Instance()->RegisterGraphicsContext(&ObservableContext::__bundle, &ObservableContext::__state);
}

//------------------------------------------------------------------------------
/**
*/
Graphics::ContextEntityId
ObservableContext::Alloc()
{
    Ids::Id32 id = observableAllocator.Alloc();
    observableAllocator.Set<Observable_EntityId>(id, Graphics::GraphicsEntityId::Invalid());
    // A reused slot keeps the node count of the entity it held before, and an observable that is
    // never set up as a model has none
    observableAllocator.Set<Observable_NumNodes>(id, 0);
    layoutVersion++;
    return id;
}

//------------------------------------------------------------------------------
/**
*/
void
ObservableContext::Dealloc(Graphics::ContextEntityId id)
{
    uint32_t numNodes = observableAllocator.Get<Observable_NumNodes>(id.id);

    // Shrink the registry and every observer's results by the nodes this observable had. Which
    // entries go does not matter, the values are refilled on every visibility pass
    const SizeT size = ObservableState.visibilityResults.Size() - numNodes;
    ResizeVisibilityResults(ObservableState.visibilityResults, size);
    const Util::Array<ObserverContext::VisibilityResultArray>& visAllocators = ObserverContext::observerAllocator.GetArray<ObserverContext::Observer_ResultArray>();
    for (IndexT i = 0; i < visAllocators.Size(); i++)
    {
        ResizeVisibilityResults(visAllocators[i], size);
    }
    observableAllocator.Dealloc(id.id);
    layoutVersion++;
}

} // namespace Visibility
