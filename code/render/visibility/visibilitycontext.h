#pragma once
//------------------------------------------------------------------------------
/**
    Contains two contexts, one for observers and one for observables

    @copyright
    (C) 2018-2020 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "graphics/graphicscontext.h"
#include "visibility.h"
#include "jobs/jobs.h"
#include "visibility/systems/visibilitysystem.h"
#include "models/model.h"
#include "models/nodes/shaderstatenode.h"
#include "materials/gpulang/materialtemplatesgpulang.h"
#include "memory/arenaallocator.h"
#include "math/clipstatus.h"
#include "coregraphics/mesh.h"

namespace Models
{
    class ModelContext;
}

namespace Visibility
{


class ObserverContext : public Graphics::GraphicsContext
{
    __DeclareContext();
public:

    /// setup entity
    static void Setup(const Graphics::GraphicsEntityId id, VisibilityEntityType entityType, Graphics::StageMask stageMask = 0xFFFF, bool isOrtho = false);

    /// run visibility testing
    static void RunVisibilityTests(const Graphics::FrameContext& ctx);
    /// runs before frame is updated
    static void GenerateDrawLists(const Graphics::FrameContext& ctx);

    /// create context
    static void Create();
    /// discard context
    static void Discard();

    /// create a box system
    static VisibilitySystem* CreateBoxSystem(const BoxSystemLoadInfo& info);
    /// create a portal system
    static VisibilitySystem* CreatePortalSystem(const PortalSystemLoadInfo& info);
    /// create octree system
    static VisibilitySystem* CreateOctreeSystem(const OctreeSystemLoadInfo& info);
    /// create quadtree system
    static VisibilitySystem* CreateQuadtreeSystem(const QuadtreeSystemLoadInfo& info);
    /// create brute force system
    static VisibilitySystem* CreateBruteforceSystem(const BruteforceSystemLoadInfo& info);

    /// wait for all visibility jobs
    static void WaitForVisibility(const Graphics::FrameContext& ctx);

#ifndef PUBLIC_BUILD
    /// render debug
    static void OnRenderDebug(uint32_t flags);
#endif

    typedef Ids::Id32 ModelAllocId;

    struct VisibilityModelCommand
    {
        uint32_t offset;
        CoreGraphics::MeshId mesh;
        Materials::MaterialId material;

#if NEBULA_GRAPHICS_DEBUG
        Util::StringAtom nodeName;
#endif
    };

    struct VisibilityDrawCommand
    {
        CoreGraphics::PrimitiveGroup primitiveGroup;
        uint32_t offset;
        uint32_t numInstances;
        uint32_t baseInstance;      // the draw's first node in VisibilityDrawList::nodes, or what the node's draw modifiers say
        bool customInstances;       // the draw instances what the node's draw modifiers say instead of nodes
        bool mirrored;              // the transforms of the draw's nodes mirror, so its triangles are turned around
    };

    struct VisibilityBatchCommand
    {
        uint32_t packetOffset;
        uint32_t numDrawPackets;
        Util::Array<VisibilityModelCommand, 256> models;
        Util::Array<VisibilityDrawCommand, 1024> draws;
    };

    struct VisibilityDrawList
    {
        Util::HashTable<const MaterialTemplatesGPULang::Entry*, VisibilityBatchCommand> visibilityTable;
        Util::Array<Models::ShaderStateNode::DrawPacket*> drawPackets;  // one for each draw
        Util::Array<uint32_t> nodes;                                    // the visible nodes in the order they are drawn
        uint32_t instanceOffset;                                        // where the nodes are in the frame's object instance buffer
    };

    /// get visibility draw list
    static const VisibilityDrawList* GetVisibilityDrawList(const Graphics::GraphicsEntityId id);
    /// get how many nodes are tested for every observer, and how many each observer saw in the last finished pass
    static SizeT GetStatistics(Util::Array<SizeT>& visibleNodes);

    static Jobs::JobSyncId jobInternalSync;
    static Jobs::JobSyncId jobInternalSync2;
    static Jobs::JobSyncId jobInternalSync3;
    static Jobs::JobSyncId jobHostSync;
    static Util::Queue<Jobs::JobId> runningJobs;

private:

    friend class ObservableContext;
    friend struct ObservableGlobalState;
    typedef Util::Array<Math::ClipStatus::Type> VisibilityResultArray;

    enum
    {
        Observer_IsOrtho,
        Observer_EntityId,
        Observer_EntityType,
        Observer_StageMask,
        Observer_ResultArray,
        Observer_DrawList,
        Observer_DrawListAllocator,
        Observer_IndexBuffer
    };

    typedef Ids::IdAllocator<
        bool                                     // observer is an orthogonal camera
        , Graphics::GraphicsEntityId               // entity id
        , VisibilityEntityType                     // type of object so we know how to get the transform
        , Graphics::StageMask                      // mask for visibility
        , VisibilityResultArray                    // visibility lookup table
        , VisibilityDrawList                       // draw list
        , Memory::ArenaAllocator<1024>             // memory allocator for draw commands
        , Util::FixedArray<uint64_t>               // index buffer
    > ObserverAllocator;
    static ObserverAllocator observerAllocator;

    /// allocate a new slice for this context
    static Graphics::ContextEntityId Alloc();
    /// deallocate a slice
    static void Dealloc(Graphics::ContextEntityId id);
    
    /// keep as ordinary array of pointers, no need to have them cache aligned
    static Util::Array<VisibilitySystem*> systems;
};

class ObservableContext : public Graphics::GraphicsContext
{
    __DeclareContext();
public:

    /// setup entity
    static void Setup(const Graphics::GraphicsEntityId id, VisibilityEntityType entityType);

    /// create context
    static void Create();
private:

    friend class ObserverContext;
    friend class Models::ModelContext;

    enum
    {
        Observable_EntityId,
        Observable_NumNodes
    };

    // observable corresponds to a single entity
    typedef Ids::IdAllocator<
        Graphics::GraphicsEntityId, // The entity id that this component is bound to
        uint32_t                      // Node instance range
    > ObservableAllocator;

    static ObservableAllocator observableAllocator;

    /// Changes whenever an observable is set up or goes away, so the observer can keep its node list between frames
    static int layoutVersion;

    /// allocate a new slice for this context
    static Graphics::ContextEntityId Alloc();
    /// deallocate a slice
    static void Dealloc(Graphics::ContextEntityId id);
};

} // namespace Visibility
