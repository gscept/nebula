//------------------------------------------------------------------------------
//  decalcontext.cc
//  (C) 2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------

#include "decalcontext.h"
#include "graphics/graphicsserver.h"
#include "resources/resourceserver.h"
#include "renderutil/drawfullscreenquad.h"
#include "clustering/clustercontext.h"
#include "graphics/cameracontext.h"
#include "graphics/view.h"
#include "frame/framesubgraph.h"
#include "frame/framecode.h"

#include "graphics/globalconstants.h"

#include "gpulang/render/system_shaders/decals_cluster.h"

#include "frame/default.h"

namespace Decals
{
DecalContext::GenericDecalAllocator DecalContext::genericDecalAllocator;
DecalContext::PBRDecalAllocator DecalContext::pbrDecalAllocator;
DecalContext::EmissiveDecalAllocator DecalContext::emissiveDecalAllocator;
__ImplementContext(DecalContext, DecalContext::genericDecalAllocator);

struct
{
    CoreGraphics::ShaderId classificationShader;
    CoreGraphics::ShaderProgramId cullProgram;
    CoreGraphics::ShaderProgramId debugProgram;
    CoreGraphics::ShaderProgramId renderPBRProgram;
    CoreGraphics::ShaderProgramId renderEmissiveProgram;
    CoreGraphics::BufferId clusterDecalIndexLists;
    CoreGraphics::BufferSet stagingClusterDecalsList;
    CoreGraphics::BufferId clusterDecalsList;
    CoreGraphics::BufferId clusterPointDecals;
    CoreGraphics::BufferId clusterSpotDecals;

    // the decals of a frame, too big for the stack
    DecalsCluster::DecalLists::STRUCT lists;
    bool warnedTooMany = false;
} decalState;

//------------------------------------------------------------------------------
/**
*/
DecalContext::DecalContext()
{
}

//------------------------------------------------------------------------------
/**
*/
DecalContext::~DecalContext()
{
}

//------------------------------------------------------------------------------
/**
*/
void
DecalContext::Create()
{
    __CreateContext();
#ifndef PUBLIC_BUILD
    __bundle.OnRenderDebug = DecalContext::OnRenderDebug;
#endif

    Graphics::GraphicsServer::Instance()->RegisterGraphicsContext(&__bundle, &__state);

    using namespace CoreGraphics;
    decalState.classificationShader = CoreGraphics::ShaderGet("shd:system_shaders/decals_cluster.gplb");

    decalState.cullProgram = ShaderGetProgram(decalState.classificationShader, CoreGraphics::ShaderFeatureMask("Cull"));
    decalState.renderPBRProgram = ShaderGetProgram(decalState.classificationShader, CoreGraphics::ShaderFeatureMask("RenderPBR"));
    decalState.renderEmissiveProgram = ShaderGetProgram(decalState.classificationShader, CoreGraphics::ShaderFeatureMask("RenderEmissive"));
#ifdef CLUSTERED_DECAL_DEBUG
    decalState.debugProgram = ShaderGetProgram(decalState.classificationShader, CoreGraphics::ShaderFeatureMask("Debug"));
#endif
    BufferCreateInfo rwbInfo;
    rwbInfo.name = "DecalIndexListsBuffer";
    rwbInfo.size = 1;
    rwbInfo.elementSize = sizeof(DecalsCluster::DecalIndexLists::STRUCT);
    rwbInfo.mode = BufferAccessMode::DeviceLocal;
    rwbInfo.usageFlags = CoreGraphics::BufferUsage::ReadWrite | CoreGraphics::BufferUsage::TransferDestination;
    rwbInfo.queueSupport = CoreGraphics::GraphicsQueueSupport | CoreGraphics::ComputeQueueSupport;
    decalState.clusterDecalIndexLists = CreateBuffer(rwbInfo);

    rwbInfo.name = "DecalLists";
    rwbInfo.elementSize = sizeof(DecalsCluster::DecalLists::STRUCT);
    decalState.clusterDecalsList = CreateBuffer(rwbInfo);

    rwbInfo.name = "DecalListsStagingBuffer";
    rwbInfo.mode = BufferAccessMode::HostLocal;
    rwbInfo.usageFlags = CoreGraphics::BufferUsage::TransferSource;
    decalState.stagingClusterDecalsList.Create(rwbInfo);

    FrameScript_default::Bind_ClusterDecalList(decalState.clusterDecalsList);
    FrameScript_default::Bind_ClusterDecalIndexLists(decalState.clusterDecalIndexLists);
    FrameScript_default::RegisterSubgraph_DecalCopy_Compute([](const CoreGraphics::CmdBufferId cmdBuf, const CoreGraphics::QueueType queue, const Math::rectangle<int>& viewport, const IndexT frame, const IndexT bufferIndex)
    {
        CoreGraphics::BufferCopy from, to;
        from.offset = 0;
        to.offset = 0;
        CmdCopy(cmdBuf, decalState.stagingClusterDecalsList.buffers[bufferIndex], { from }, decalState.clusterDecalsList, { to }, sizeof(DecalsCluster::DecalLists::STRUCT));
    }, {
        { FrameScript_default::BufferIndex::ClusterDecalList, CoreGraphics::PipelineStage::TransferWrite }
    });

    FrameScript_default::RegisterSubgraph_DecalCull_Compute([](const CoreGraphics::CmdBufferId cmdBuf, const CoreGraphics::QueueType queue, const Math::rectangle<int>& viewport, const IndexT frame, const IndexT bufferIndex)
    {
        CmdSetShaderProgram(cmdBuf, decalState.cullProgram, queue);

        // Run chunks of 1024 threads at a time
        std::array<SizeT, 3> dimensions = Clustering::ClusterContext::GetClusterDimensions();

        CmdDispatch(cmdBuf, Math::ceil((dimensions[0] * dimensions[1] * dimensions[2]) / 64.0f), 1, 1);
    }, {
        { FrameScript_default::BufferIndex::ClusterDecalList, CoreGraphics::PipelineStage::ComputeShaderRead }
        , { FrameScript_default::BufferIndex::ClusterDecalIndexLists, CoreGraphics::PipelineStage::ComputeShaderWrite }
        , { FrameScript_default::BufferIndex::ClusterBuffer, CoreGraphics::PipelineStage::ComputeShaderRead }
    });
}

//------------------------------------------------------------------------------
/**
*/
void
DecalContext::Discard()
{
}

//------------------------------------------------------------------------------
/**
    The context owns a decal's textures: one that is replaced is discarded, and the new one is asked for whole,
    as a decal has no mesh to pick its detail from.
*/
static void
ReplaceTexture(const Resources::ResourceId old, const Resources::ResourceId tex)
{
    if (old == tex)
    {
        return;
    }
    if (old != Resources::InvalidResourceId)
    {
        Resources::DiscardResource(old);
    }
    if (tex != Resources::InvalidResourceId)
    {
        Resources::SetMinLod(tex, 0.0f, false);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
DecalContext::SetupDecalPBR(
    const Graphics::GraphicsEntityId id,
    const Math::mat4 transform,
    const Resources::ResourceId albedo,
    const Resources::ResourceId normal,
    const Resources::ResourceId material,
    const bool albedoColor,
    const Graphics::StageMask stageMask
)
{
    const Graphics::ContextEntityId cid = GetContextId(id);
    Ids::Id32 decal = pbrDecalAllocator.Alloc();
    pbrDecalAllocator.Set<DecalPBR_Albedo>(decal, albedo);
    pbrDecalAllocator.Set<DecalPBR_Normal>(decal, normal);
    pbrDecalAllocator.Set<DecalPBR_Material>(decal, material);
    pbrDecalAllocator.Set<DecalPBR_AlbedoColor>(decal, albedoColor);

    for (const Resources::ResourceId& tex : { albedo, normal, material })
    {
        ReplaceTexture(Resources::InvalidResourceId, tex);
    }

    genericDecalAllocator.Set<Decal_Transform>(cid.id, transform);
    genericDecalAllocator.Set<Decal_Type>(cid.id, PBRDecal);
    genericDecalAllocator.Set<Decal_TypedId>(cid.id, decal);
    genericDecalAllocator.Set<Decal_StageMask>(cid.id, stageMask);
}

//------------------------------------------------------------------------------
/**
*/
void
DecalContext::SetupDecalEmissive(
    const Graphics::GraphicsEntityId id,
    const Math::mat4 transform,
    const Resources::ResourceId emissive,
    const Graphics::StageMask stageMask
)
{
    const Graphics::ContextEntityId cid = GetContextId(id);
    Ids::Id32 decal = emissiveDecalAllocator.Alloc();
    emissiveDecalAllocator.Set<DecalEmissive_Emissive>(decal, emissive);

    genericDecalAllocator.Set<Decal_Transform>(cid.id, transform);
    genericDecalAllocator.Set<Decal_Type>(cid.id, EmissiveDecal);
    genericDecalAllocator.Set<Decal_TypedId>(cid.id, decal);
    genericDecalAllocator.Set<Decal_StageMask>(cid.id, stageMask);
}

//------------------------------------------------------------------------------
/**
*/
void
DecalContext::SetAlbedoTexture(const Graphics::GraphicsEntityId id, const Resources::ResourceId albedo)
{
    const Graphics::ContextEntityId cid = GetContextId(id);
    if (cid == Graphics::ContextEntityId::Invalid())
        return;

    n_assert(genericDecalAllocator.Get<Decal_Type>(cid.id) == PBRDecal);
    Ids::Id32 decal = genericDecalAllocator.Get<Decal_TypedId>(cid.id);
    ReplaceTexture(pbrDecalAllocator.Get<DecalPBR_Albedo>(decal), albedo);
    pbrDecalAllocator.Set<DecalPBR_Albedo>(decal, albedo);
}

//------------------------------------------------------------------------------
/**
*/
void
DecalContext::SetNormalTexture(const Graphics::GraphicsEntityId id, const Resources::ResourceId normal)
{
    const Graphics::ContextEntityId cid = GetContextId(id);
    if (cid == Graphics::ContextEntityId::Invalid())
        return;

    n_assert(genericDecalAllocator.Get<Decal_Type>(cid.id) == PBRDecal);
    Ids::Id32 decal = genericDecalAllocator.Get<Decal_TypedId>(cid.id);
    ReplaceTexture(pbrDecalAllocator.Get<DecalPBR_Normal>(decal), normal);
    pbrDecalAllocator.Set<DecalPBR_Normal>(decal, normal);
}

//------------------------------------------------------------------------------
/**
*/
void
DecalContext::SetMaterialTexture(const Graphics::GraphicsEntityId id, const Resources::ResourceId material)
{
    const Graphics::ContextEntityId cid = GetContextId(id);
    if (cid == Graphics::ContextEntityId::Invalid())
        return;

    n_assert(genericDecalAllocator.Get<Decal_Type>(cid.id) == PBRDecal);
    Ids::Id32 decal = genericDecalAllocator.Get<Decal_TypedId>(cid.id);
    ReplaceTexture(pbrDecalAllocator.Get<DecalPBR_Material>(decal), material);
    pbrDecalAllocator.Set<DecalPBR_Material>(decal, material);
}

//------------------------------------------------------------------------------
/**
*/
void
DecalContext::SetEmissiveTexture(const Graphics::GraphicsEntityId id, const Resources::ResourceId emissive)
{
    const Graphics::ContextEntityId cid = GetContextId(id);
    if (cid == Graphics::ContextEntityId::Invalid())
        return;

    n_assert(genericDecalAllocator.Get<Decal_Type>(cid.id) == EmissiveDecal);
    Ids::Id32 decal = genericDecalAllocator.Get<Decal_TypedId>(cid.id);
    emissiveDecalAllocator.Set<DecalEmissive_Emissive>(decal, emissive);
}

//------------------------------------------------------------------------------
/**
*/
void
DecalContext::SetTransform(const Graphics::GraphicsEntityId id, const Math::mat4 transform)
{
    Graphics::ContextEntityId ctxId = GetContextId(id);
    if (ctxId == Graphics::ContextEntityId::Invalid())
        return;

    genericDecalAllocator.Set<Decal_Transform>(ctxId.id, transform);
}

//------------------------------------------------------------------------------
/**
*/
Math::mat4
DecalContext::GetTransform(const Graphics::GraphicsEntityId id)
{
    Graphics::ContextEntityId ctxId = GetContextId(id);
    return genericDecalAllocator.Get<Decal_Transform>(ctxId.id);
}

//------------------------------------------------------------------------------
/**
*/
void
DecalContext::UpdateDecals(const Graphics::FrameContext& ctx)
{
    using namespace CoreGraphics;
    const Util::Array<DecalType>& types = genericDecalAllocator.GetArray<Decal_Type>();
    const Util::Array<Ids::Id32>& typeIds = genericDecalAllocator.GetArray<Decal_TypedId>();
    const Util::Array<Math::mat4>& transforms = genericDecalAllocator.GetArray<Decal_Transform>();
    const Util::Array<Graphics::StageMask>& stageMasks = genericDecalAllocator.GetArray<Decal_StageMask>();

    const SizeT maxPbrDecals = sizeof(decalState.lists.PBRDecals) / sizeof(decalState.lists.PBRDecals[0]);
    const SizeT maxEmissiveDecals = sizeof(decalState.lists.EmissiveDecals) / sizeof(decalState.lists.EmissiveDecals[0]);
    SizeT numPbrDecals = 0;
    SizeT numEmissiveDecals = 0;
    IndexT i;
    for (i = 0; i < types.Size(); i++)
    {
        switch (types[i])
        {
        case PBRDecal:
        {
            if (numPbrDecals == maxPbrDecals)
            {
                if (!decalState.warnedTooMany)
                {
                    n_warning("DecalContext: more than %d PBR decals, the others are not drawn\n", maxPbrDecals);
                    decalState.warnedTooMany = true;
                }
                break;
            }
            const Ids::Id32 typeId = typeIds[i];
            // a decal is drawn once its albedo, which holds its opacity, has loaded
            if (pbrDecalAllocator.Get<DecalPBR_Albedo>(typeId) == Resources::InvalidResourceId)
            {
                break;
            }
            auto& pbrDecal = decalState.lists.PBRDecals[numPbrDecals];
            Math::bbox bbox(transforms[i]);
            bbox.pmin.store(pbrDecal.bboxMin);
            bbox.pmax.store(pbrDecal.bboxMax);
            const Resources::ResourceId normal = pbrDecalAllocator.Get<DecalPBR_Normal>(typeId);
            const Resources::ResourceId material = pbrDecalAllocator.Get<DecalPBR_Material>(typeId);
            pbrDecal.albedo = TextureGetBindlessHandle(pbrDecalAllocator.Get<DecalPBR_Albedo>(typeId));
            pbrDecal.normal = normal != Resources::InvalidResourceId ? TextureGetBindlessHandle(normal) : 0;
            pbrDecal.material = material != Resources::InvalidResourceId ? TextureGetBindlessHandle(material) : 0;
            pbrDecal.flags = (pbrDecalAllocator.Get<DecalPBR_AlbedoColor>(typeId) ? DecalsCluster::DECAL_HAS_ALBEDO : 0)
                | (normal != Resources::InvalidResourceId ? DecalsCluster::DECAL_HAS_NORMAL : 0)
                | (material != Resources::InvalidResourceId ? DecalsCluster::DECAL_HAS_MATERIAL : 0);
            Math::mat4 inverse = Math::inverse(transforms[i]);
            inverse.store(&pbrDecal.invModel[0][0]);
            // the decal projects along its z axis, its texture's u runs along x
            Math::normalize(transforms[i].z_axis()).store3(pbrDecal.direction);
            Math::normalize(transforms[i].x_axis()).store3(pbrDecal.tangent);
            pbrDecal.stageMask = stageMasks[i];
            numPbrDecals++;
            break;
        }
        case EmissiveDecal:
        {
            if (numEmissiveDecals == maxEmissiveDecals)
            {
                break;
            }
            auto& emissiveDecal = decalState.lists.EmissiveDecals[numEmissiveDecals];
            Math::bbox bbox(transforms[i]);
            bbox.pmin.store(emissiveDecal.bboxMin);
            bbox.pmax.store(emissiveDecal.bboxMax);
            Math::inverse(transforms[i]).store(&emissiveDecal.invModel[0][0]);
            Math::normalize(transforms[i].z_axis()).store3(emissiveDecal.direction);
            emissiveDecal.emissive = TextureGetBindlessHandle(emissiveDecalAllocator.Get<DecalEmissive_Emissive>(typeIds[i]));
            emissiveDecal.stageMask = stageMasks[i];
            numEmissiveDecals++;
            break;
        }
        }
    }

    // setup uniforms
    DecalsCluster::DecalUniforms::STRUCT decalUniforms;
    decalUniforms.NumDecalClusters = Clustering::ClusterContext::GetNumClusters();
    decalUniforms.NumPBRDecals = numPbrDecals;
    decalUniforms.NumEmissiveDecals = numEmissiveDecals;
    //decalUniforms.NormalBufferCopy = TextureGetBindlessHandle(normalCopyTex);
    decalUniforms.StencilBuffer = TextureGetStencilBindlessHandle(FrameScript_default::Texture_ZBuffer());

    IndexT bufferIndex = CoreGraphics::GetBufferedFrameIndex();

    auto frameResourceTables = Graphics::GetFrameResourceTables(bufferIndex);
    auto tableQueues = Graphics::GetTableQueues();
    IndexT tableIt = 0;
    for (auto& table : frameResourceTables)
    {
        uint64_t offset = SetConstants(decalUniforms, tableQueues[tableIt]);
        ResourceTableSetRWBuffer(table, { decalState.clusterDecalIndexLists, Shared::DecalIndexLists::BINDING, 0, NEBULA_WHOLE_BUFFER_SIZE, 0 });
        ResourceTableSetRWBuffer(table, { decalState.clusterDecalsList, Shared::DecalLists::BINDING, 0, NEBULA_WHOLE_BUFFER_SIZE, 0 });
        ResourceTableSetConstantBuffer(table, { CoreGraphics::GetConstantBuffer(bufferIndex, tableQueues[tableIt]), Shared::DecalUniforms::BINDING, 0, sizeof(Shared::DecalUniforms::STRUCT), offset });
        ResourceTableCommitChanges(table);
        tableIt++;
    }
    

    // update the list of decals
    if (numPbrDecals > 0 || numEmissiveDecals > 0)
    {
        CoreGraphics::BufferUpdate(decalState.stagingClusterDecalsList.buffers[bufferIndex], decalState.lists);
        CoreGraphics::BufferFlush(decalState.stagingClusterDecalsList.buffers[bufferIndex]);
    }
}

#ifndef PUBLIC_BUILD
//------------------------------------------------------------------------------
/**
    Todo: Right now, we just render a box,
    but probably we want some type of mesh to illustrate this is a decal,
    and not some 'empty' object
*/
void
DecalContext::OnRenderDebug(uint32_t flags)
{
    using namespace CoreGraphics;
    const Util::Array<DecalType>& types = genericDecalAllocator.GetArray<Decal_Type>();
    const Util::Array<Math::mat4>& transforms = genericDecalAllocator.GetArray<Decal_Transform>();
    ShapeRenderer* shapeRenderer = ShapeRenderer::Instance();
    IndexT i;
    for (i = 0; i < types.Size(); i++)
    {
        switch (types[i])
        {
        case PBRDecal:
        {
            RenderShape shape;
            shape.SetupSimpleShape(
                RenderShape::Box, RenderShape::RenderFlag(RenderShape::CheckDepth), Math::vec4(0.8, 0.1, 0.1, 0.2), transforms[i]);

            shapeRenderer->AddShape(shape);
            break;
        }
        case EmissiveDecal:
        {
            RenderShape shape;
            shape.SetupSimpleShape(
                RenderShape::Box, RenderShape::RenderFlag(RenderShape::CheckDepth), Math::vec4(0.1, 0.8, 0.1, 0.2), transforms[i]);

            shapeRenderer->AddShape(shape);
            break;
        }
        }
    }
}
#endif

//------------------------------------------------------------------------------
/**
*/
Graphics::ContextEntityId
DecalContext::Alloc()
{
    return genericDecalAllocator.Alloc();
}

//------------------------------------------------------------------------------
/**
*/
void
DecalContext::Dealloc(Graphics::ContextEntityId id)
{
    Ids::Id32 typeId = genericDecalAllocator.Get<Decal_TypedId>(id.id);
    DecalContext::DecalType type = genericDecalAllocator.Get<Decal_Type>(id.id);
    switch (type)
    {
    case PBRDecal:
    {
        for (const Resources::ResourceId& tex : { pbrDecalAllocator.Get<DecalPBR_Albedo>(typeId), pbrDecalAllocator.Get<DecalPBR_Normal>(typeId), pbrDecalAllocator.Get<DecalPBR_Material>(typeId) })
        {
            if (tex != Resources::InvalidResourceId)
            {
                Resources::DiscardResource(tex);
            }
        }
        pbrDecalAllocator.Dealloc(typeId);
        break;
    }
    case EmissiveDecal:
    {
        Resources::DiscardResource(emissiveDecalAllocator.Get<DecalEmissive_Emissive>(typeId));
        emissiveDecalAllocator.Dealloc(typeId);
        break;
    }
    }
}

} // namespace Decals
