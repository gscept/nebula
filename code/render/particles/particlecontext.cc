//------------------------------------------------------------------------------
//  particlecontext.cc
//  (C) 2018-2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------

#include "particlecontext.h"
#include "graphics/graphicsserver.h"
#include "models/modelcontext.h"
#include "materials/material.h"
#include "particles/emitterdesc.h"
#include "graphics/cameracontext.h"
#include "graphics/view.h"
#include "visibility/visibilitycontext.h"
#include "particleloader.h"
#include "gpulang/render/system_shaders/particle.h"
#include "frame/default.h"

using namespace Graphics;
using namespace Models;
namespace Particles
{

ParticleContext::ParticleContextAllocator ParticleContext::particleContextAllocator;
__ImplementContext(ParticleContext, ParticleContext::particleContextAllocator);

extern void JobStep(const ParticleJobUniformData* perSystemUniforms, const float stepTime, unsigned int numParticles,
             const Particle* particles_input, Particle* particles_output, Particle* livingParticles,
             ParticleJobSliceOutputData* sliceOutput);

/// the step the prewarm runs in
static const float PrewarmStepTime = 1.0f / 30.0f;
/// a frame that took longer than this is stepped as if it took this long
static const Timing::Time MaxStepTime = 0.5;
Threading::Interlocked::AtomicCounter allSystemsCompleteCounter = 0;
Threading::Interlocked::AtomicCounter ParticleContext::ConstantUpdateCounter = 0;
Threading::Event ParticleContext::totalCompletionEvent;

struct
{
    CoreGraphics::BufferId geometryVbo;
    CoreGraphics::BufferId geometryIbo;
    Util::FixedArray<CoreGraphics::VertexAlloc> vertexAllocs;
    Util::FixedArray<CoreGraphics::BufferId> vbos;
    Util::FixedArray<SizeT> vboSizes;
    Util::FixedArray<byte*> mappedVertices;
    byte* vertexPtr;

    SizeT vertexSize;

    Util::Array<CoreGraphics::VertexComponent> particleComponents;
    CoreGraphics::VertexLayoutId layout;
    CoreGraphics::PrimitiveGroup primGroup;

    SizeT numParticlesThisFrame;
} state;

//------------------------------------------------------------------------------
/**
*/
ParticleContext::ParticleContext()
{
}

//------------------------------------------------------------------------------
/**
*/
ParticleContext::~ParticleContext()
{
    // empty
}

//------------------------------------------------------------------------------
/**
*/
void 
ParticleContext::Create()
{
    __CreateContext();
#ifndef PUBLIC_BUILD
    __bundle.OnRenderDebug = ParticleContext::OnRenderDebug;
#endif

    Graphics::GraphicsServer::Instance()->RegisterGraphicsContext(&__bundle, &__state);

    // setup particle geometry buffer
    Util::Array<CoreGraphics::VertexComponent> cornerComponents;
    cornerComponents.Append(CoreGraphics::VertexComponent(0, CoreGraphics::VertexComponent::Float2, 0));
    float cornerVertexData[] = { 0, 0,  1, 0,  1, 1,  0, 1 };
    CoreGraphics::VertexLayoutId cornerLayout = CoreGraphics::CreateVertexLayout({ .name = "Corner"_atm, .comps = cornerComponents });

    CoreGraphics::BufferCreateInfo vboInfo, iboInfo;
    vboInfo.name = "Particle Geometry Vertex Buffer";
    vboInfo.size = 4;
    vboInfo.elementSize = CoreGraphics::VertexLayoutGetSize(cornerLayout);
    vboInfo.mode = CoreGraphics::DeviceLocal;
    vboInfo.usageFlags = CoreGraphics::BufferUsage::Vertex;
    vboInfo.dataSize = sizeof(cornerVertexData);
    vboInfo.data = cornerVertexData;
    state.geometryVbo = CoreGraphics::CreateBuffer(vboInfo);

    // setup the corner index buffer
    ushort cornerIndexData[] = { 0, 1, 2, 2, 3, 0 };
    iboInfo.name = "Particle Geometry Index Buffer";
    iboInfo.size = 6;
    iboInfo.elementSize = CoreGraphics::IndexType::SizeOf(CoreGraphics::IndexType::Index16);
    iboInfo.mode = CoreGraphics::DeviceLocal;
    iboInfo.usageFlags = CoreGraphics::BufferUsage::Index;
    iboInfo.data = cornerIndexData;
    iboInfo.dataSize = sizeof(cornerIndexData);
    state.geometryIbo = CoreGraphics::CreateBuffer(iboInfo);

    // save vertex components so we can allocate a buffer later
    state.particleComponents.Append(CoreGraphics::VertexComponent(1, CoreGraphics::VertexComponent::Float4, 1, CoreGraphics::VertexComponent::PerInstance, 1));   // Particle::position
    state.particleComponents.Append(CoreGraphics::VertexComponent(2, CoreGraphics::VertexComponent::Float4, 1, CoreGraphics::VertexComponent::PerInstance, 1));   // Particle::stretchPosition, w: Particle::particleId
    state.particleComponents.Append(CoreGraphics::VertexComponent(3, CoreGraphics::VertexComponent::Float4, 1, CoreGraphics::VertexComponent::PerInstance, 1));   // Particle::color
    state.particleComponents.Append(CoreGraphics::VertexComponent(4, CoreGraphics::VertexComponent::Float4, 1, CoreGraphics::VertexComponent::PerInstance, 1));   // Particle::uvMinMax
    state.particleComponents.Append(CoreGraphics::VertexComponent(5, CoreGraphics::VertexComponent::Float4, 1, CoreGraphics::VertexComponent::PerInstance, 1));   // sin and cos of Particle::rotation, Particle::sizeX, Particle::sizeY

    SizeT numFrames = CoreGraphics::GetNumBufferedFrames();
    state.vertexAllocs.Resize(numFrames);
    state.vbos.Resize(numFrames);
    state.vboSizes.Resize(numFrames);
    state.mappedVertices.Resize(numFrames);
    for (IndexT i = 0; i < numFrames; i++)
    {
        state.vbos[i] = CoreGraphics::InvalidBufferId;
        state.vboSizes[i] = 0;
        state.mappedVertices[i] = nullptr;
        state.vertexAllocs[i] = CoreGraphics::VertexAlloc {0, 0, 0};
    }

    Util::Array<CoreGraphics::VertexComponent> layoutComponents;
    layoutComponents.AppendArray(cornerComponents);
    layoutComponents.AppendArray(state.particleComponents);
    CoreGraphics::VertexLayoutCreateInfo vloInfo;
    state.layout = CoreGraphics::CreateVertexLayout({ .name = "Particle"_atm, .comps = layoutComponents });
    state.vertexSize = sizeof(Math::vec4) * 5; // 5 vertex attibutes using vec4

    state.primGroup.SetBaseIndex(0);
    state.primGroup.SetNumIndices(6);
    state.primGroup.SetBaseVertex(0);
    state.primGroup.SetNumVertices(4);

    FrameScript_default::RegisterSubgraph_ParticlePrepare_Compute(
        [](CoreGraphics::CmdBufferId cmdBuf,
           CoreGraphics::QueueType queue,
           const Math::rectangle<int>& viewport,
           IndexT frameIndex,
           IndexT bufferIndex)
        {
            if (state.vertexAllocs[bufferIndex].size > 0)
            {
                // the vertex pool is shared with the mesh streamer, which holds it while it uploads
                CoreGraphics::BufferIdLock _0(CoreGraphics::GetVertexBuffer());
                CoreGraphics::BufferIdLock _1(state.vbos[bufferIndex]);
                CoreGraphics::BufferCopy fromCopy, toCopy;
                fromCopy.offset = 0;
                toCopy.offset = state.vertexAllocs[bufferIndex].offset;

                CoreGraphics::BarrierPush(
                    cmdBuf,
                    CoreGraphics::PipelineStage::VertexShaderRead,
                    CoreGraphics::PipelineStage::TransferWrite,
                    CoreGraphics::BarrierDomain::Global,
                    {
                        CoreGraphics::BufferBarrierInfo {
                            .buf = CoreGraphics::GetVertexBuffer(),
                            .subres =
                                CoreGraphics::BufferSubresourceInfo(toCopy.offset, state.vertexAllocs[bufferIndex].size)
                        }
                    }
                );
                CoreGraphics::BarrierPush(
                    cmdBuf,
                    CoreGraphics::PipelineStage::HostWrite,
                    CoreGraphics::PipelineStage::TransferRead,
                    CoreGraphics::BarrierDomain::Global,
                    {
                        CoreGraphics::BufferBarrierInfo {
                            .buf = state.vbos[bufferIndex],
                            .subres =
                                CoreGraphics::BufferSubresourceInfo(0, state.vertexAllocs[bufferIndex].size)
                        }
                    }
                );
                CoreGraphics::CmdCopy(
                    cmdBuf,
                    state.vbos[bufferIndex],
                    {fromCopy},
                    CoreGraphics::GetVertexBuffer(),
                    {toCopy},
                    state.vertexAllocs[bufferIndex].size
                );

                CoreGraphics::BarrierPop(cmdBuf);
                CoreGraphics::BarrierPop(cmdBuf);
            }
        }
    );
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleContext::Setup(const Graphics::GraphicsEntityId id, const IO::Path& particleResource, Graphics::StageMask stageMask, const Math::mat4& transform)
{
    const ContextEntityId setupId = GetContextId(id);
    n_assert_fmt(setupId != InvalidContextEntityId, "Entity %d is not registered in ParticleContext", id.HashCode());
    particleContextAllocator.Set<Stages>(setupId.id, stageMask);

    Resources::ResourceId particleRes = Resources::CreateResource(particleResource, "particle", [id, transform](Resources::ResourceId res)
        {
            // the entity can be gone by the time the effect is loaded
            if (!Graphics::GraphicsServer::Instance()->IsValidGraphicsEntity(id) || !ParticleContext::IsEntityRegistered(id))
            {
                return;
            }
            // an effect that is loaded already calls back before CreateResource returned its id
            particleContextAllocator.Set<ParticleResource>(GetContextId(id).id, res);
            ParticleContext::SetupSystems(id, transform);
        },
        [particleResource](Resources::ResourceId res)
        {
            n_warning("Particle effect '%s' failed to load\n", particleResource.AsString().AsCharPtr());
        }
    );
    particleContextAllocator.Set<ParticleResource>(setupId.id, particleRes);
}

//------------------------------------------------------------------------------
/**
    The emitters are drawn as nodes of a model made for the entity, each with its emitter's
    material. The mesh is a container, the frame's particle vertices are put in it each frame.
*/
void
ParticleContext::SetupSystems(const Graphics::GraphicsEntityId id, const Math::mat4& transform)
{
    const ContextEntityId cid = GetContextId(id);
    const Resources::ResourceId res = particleContextAllocator.Get<ParticleResource>(cid.id);
    const Graphics::StageMask stageMask = particleContextAllocator.Get<Stages>(cid.id);
    const ParticleEmitters& emitters = ParticleResourceGetEmitters(res);

    Util::Array<IndexT> primitiveGroups;
    Util::Array<CoreGraphics::MeshId> meshes;
    Util::Array<Materials::MaterialId> materials;
    for (IndexT i = 0; i < emitters.descs.Size(); i++)
    {
        primitiveGroups.Append(0);
        meshes.Append(Particles::DefaultEmitterMesh);
        materials.Append(emitters.materials[i].resource);
    }

    // the model context picks texture detail from a node's primitive group, which has no extent for a particle
    // container, so the emitters' textures are asked for whole, as decals do
    for (IndexT i = 0; i < materials.Size(); i++)
    {
        Materials::MaterialSetLowestLod(materials[i], 0.0f);
    }

    Models::ModelContext::RegisterEntity(id);
    Models::ModelContext::Setup(id, emitters.transform, meshes, materials, primitiveGroups, stageMask);
    Models::ModelContext::SetTransform(id, transform);

    Visibility::ObservableContext::RegisterEntity(id);
    Visibility::ObservableContext::Setup(id, Visibility::VisibilityEntityType::Model);

    particleContextAllocator.Set<ModelId>(cid.id, Models::ModelContext::GetContextId(id));
    particleContextAllocator.Set<ModelContextId>(cid.id, id);

    const Models::NodeInstanceRange& range = ModelContext::GetModelRenderableRange(id);
    const Models::ModelContext::ModelInstance::Renderable& renderables = ModelContext::GetModelRenderables();

    Util::Array<ParticleSystemRuntime>& systems = particleContextAllocator.Get<ParticleSystems>(cid.id);
    n_assert(systems.IsEmpty());
    for (IndexT i = 0; i < emitters.descs.Size(); i++)
    {
        const EmitterDesc& desc = emitters.descs[i];
        ParticleSystemRuntime& system = systems.Emplace();
        system.desc = &desc;
        system.renderableIndex = i;
        system.localTransform = emitters.transform[i];
        system.particles.SetCapacity(desc.capacity);
        system.particlesToRender.Resize(desc.capacity);
        system.outputData = ParticleJobSliceOutputData();

        CoreGraphics::PrimitiveGroup primGroup;
        primGroup.SetBaseIndex(0);
        primGroup.SetNumIndices(6);
        primGroup.SetBaseVertex(0);
        primGroup.SetNumVertices(0);
        renderables.nodePrimitiveGroup[range.begin + i] = primGroup;
        renderables.nodePrimitiveGroupIndex[range.begin + i] = 0;

        system.meshPerFrame.Resize(CoreGraphics::GetNumBufferedFrames());
        for (IndexT j = 0; j < system.meshPerFrame.Size(); j++)
        {
            CoreGraphics::MeshCreateInfo meshInfo;
            meshInfo.indexBuffer = ParticleContext::GetParticleIndexBuffer();
            meshInfo.indexType = CoreGraphics::IndexType::Index16;
            meshInfo.vertexLayout = ParticleContext::GetParticleVertexLayout();
            meshInfo.topology = CoreGraphics::PrimitiveTopology::TriangleList;
            CoreGraphics::VertexStream cornerStream, pointStream;
            cornerStream.index = 0;
            cornerStream.offset = 0;
            cornerStream.vertexBuffer = ParticleContext::GetParticleVertexBuffer();
            pointStream.index = 1;
            pointStream.offset = 0;
            pointStream.vertexBuffer = CoreGraphics::GetVertexBuffer();

            meshInfo.streams.Append(cornerStream);
            meshInfo.streams.Append(pointStream);
            meshInfo.primitiveGroups.Append(primGroup);
            system.meshPerFrame[j] = CoreGraphics::CreateMesh(meshInfo);
        }
    }
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleContext::DiscardSystems(const Graphics::GraphicsEntityId id)
{
    const ContextEntityId cid = GetContextId(id);
    Util::Array<ParticleSystemRuntime>& systems = particleContextAllocator.Get<ParticleSystems>(cid.id);
    for (ParticleSystemRuntime& system : systems)
    {
        for (IndexT i = 0; i < system.meshPerFrame.Size(); i++)
        {
            CoreGraphics::DestroyMesh(system.meshPerFrame[i]);
        }
    }
    systems.Clear();

    if (Visibility::ObservableContext::IsEntityRegistered(id))
    {
        Visibility::ObservableContext::DeregisterEntityImmediate(id);
    }
    if (Models::ModelContext::IsEntityRegistered(id))
    {
        Models::ModelContext::DeregisterEntityImmediate(id);
    }
    particleContextAllocator.Set<ModelId>(cid.id, Graphics::InvalidContextEntityId);
    particleContextAllocator.Set<ModelContextId>(cid.id, Graphics::InvalidGraphicsEntityId);
}

//------------------------------------------------------------------------------
/**
    The model and visibility registrations are the owner's to take back, the context only lets go
    of what it made: the per frame meshes and the effect. A slot is used again as it was left, so
    it is reset here.
*/
void
ParticleContext::Dealloc(Graphics::ContextEntityId id)
{
    Util::Array<ParticleSystemRuntime>& systems = particleContextAllocator.Get<ParticleSystems>(id.id);
    for (ParticleSystemRuntime& system : systems)
    {
        for (IndexT i = 0; i < system.meshPerFrame.Size(); i++)
        {
            CoreGraphics::DestroyMesh(system.meshPerFrame[i]);
        }
    }
    systems.Clear();

    Resources::ResourceId& resource = particleContextAllocator.Get<ParticleResource>(id.id);
    if (resource != Resources::InvalidResourceId)
    {
        Resources::DiscardResource(resource);
    }
    resource = Resources::InvalidResourceId;
    particleContextAllocator.Set<ModelId>(id.id, Graphics::InvalidContextEntityId);
    particleContextAllocator.Set<ModelContextId>(id.id, Graphics::InvalidGraphicsEntityId);
    particleContextAllocator.Set<Runtime>(id.id, ParticleRuntime());
    particleContextAllocator.Set<Stages>(id.id, Graphics::ALL_STAGE_MASK);
    particleContextAllocator.Dealloc(id.id);
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleContext::ShowParticle(const Graphics::GraphicsEntityId id)
{
    const ContextEntityId cid = GetContextId(id);
    particleContextAllocator.Get<Runtime>(cid.id).hidden = false;
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleContext::HideParticle(const Graphics::GraphicsEntityId id)
{
    const ContextEntityId cid = GetContextId(id);
    particleContextAllocator.Get<Runtime>(cid.id).hidden = true;
}

//------------------------------------------------------------------------------
/**
    Play works before the effect is loaded, the emitters start when it is
*/
void
ParticleContext::Play(const Graphics::GraphicsEntityId id, const PlayMode mode)
{
    const ContextEntityId cid = GetContextId(id);
    ParticleRuntime& runtime = particleContextAllocator.Get<Runtime>(cid.id);
    if (runtime.playing && mode == IgnoreIfPlaying)
    {
        return;
    }
    runtime.playing = true;
    runtime.stopping = false;
    runtime.time = 0.0f;
    runtime.stepTime = 0.0;

    Util::Array<ParticleSystemRuntime>& systems = particleContextAllocator.Get<ParticleSystems>(cid.id);
    for (ParticleSystemRuntime& system : systems)
    {
        ResetSystem(system);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleContext::Stop(const Graphics::GraphicsEntityId id)
{
    const ContextEntityId cid = GetContextId(id);
    ParticleRuntime& runtime = particleContextAllocator.Get<Runtime>(cid.id);
    runtime.stopping = true;
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleContext::SetSpeed(const Graphics::GraphicsEntityId id, float speed)
{
    const ContextEntityId cid = GetContextId(id);
    particleContextAllocator.Get<Runtime>(cid.id).speed = Math::max(speed, 0.0f);
}

//------------------------------------------------------------------------------
/**
*/
SizeT
ParticleContext::GetNumParticles(const Graphics::GraphicsEntityId id)
{
    const ContextEntityId cid = GetContextId(id);
    SizeT count = 0;
    for (const ParticleSystemRuntime& system : particleContextAllocator.Get<ParticleSystems>(cid.id))
    {
        count += system.outputData.numParticlesToRender;
    }
    return count;
}

//------------------------------------------------------------------------------
/**
*/
bool
ParticleContext::IsReady(const Graphics::GraphicsEntityId id)
{
    const ContextEntityId cid = GetContextId(id);
    return particleContextAllocator.Get<ModelContextId>(cid.id) != Graphics::InvalidGraphicsEntityId;
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleContext::SetStageMask(const Graphics::GraphicsEntityId id, Graphics::StageMask stageMask)
{
    const ContextEntityId cid = GetContextId(id);
    particleContextAllocator.Set<Stages>(cid.id, stageMask);
    if (Models::ModelContext::IsEntityRegistered(id))
    {
        Models::ModelContext::SetStageMask(id, stageMask);
    }
}

//------------------------------------------------------------------------------
/**
    Runs before the model context's transform jobs, so the models can be made again. An effect that
    has the same emitters with the same materials keeps its particles and clocks, its emitters just
    behave the new way, so an edit shows while it is dragged. Any other change makes the instance
    again, and its emitters start over.
*/
void
ParticleContext::ApplyChanges(const Graphics::FrameContext& ctx)
{
    ParticleResourceApplyReplacements([](const Resources::ResourceId res, const ParticleEmitters& old)
    {
        const ParticleEmitters& emitters = ParticleResourceGetEmitters(res);
        bool sameModel = old.descs.Size() == emitters.descs.Size();
        for (IndexT i = 0; sameModel && i < emitters.materials.Size(); i++)
        {
            sameModel = old.materials[i] == emitters.materials[i];
        }

        const Util::Array<Resources::ResourceId>& resources = particleContextAllocator.GetArray<ParticleResource>();
        const Util::Array<Graphics::GraphicsEntityId>& entities = particleContextAllocator.GetArray<ModelContextId>();
        for (IndexT i = 0; i < resources.Size(); i++)
        {
            // an instance that is still loading sets itself up with the new effect
            if (resources[i] != res || entities[i] == Graphics::InvalidGraphicsEntityId)
            {
                continue;
            }
            const Graphics::GraphicsEntityId id = entities[i];
            if (sameModel)
            {
                Util::Array<ParticleSystemRuntime>& systems = particleContextAllocator.Get<ParticleSystems>(i);
                for (IndexT j = 0; j < systems.Size(); j++)
                {
                    ParticleSystemRuntime& system = systems[j];
                    system.desc = &emitters.descs[j];
                    system.localTransform = emitters.transform[j];
                    if (system.particles.Capacity() != system.desc->capacity)
                    {
                        system.particles.SetCapacity(system.desc->capacity);
                        system.particlesToRender.Resize(system.desc->capacity);
                        system.outputData = ParticleJobSliceOutputData();
                    }
                }
            }
            else
            {
                const Math::mat4 transform = Models::ModelContext::GetTransform(id);
                ParticleContext::DiscardSystems(id);
                ParticleContext::SetupSystems(id, transform);
            }
        }
    });
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleContext::ResetSystem(ParticleSystemRuntime& srt)
{
    srt.particles.Reset();
    srt.emitterTime = 0.0f;
    srt.loop = 0;
    srt.nextBurst = 0;
    srt.spawnAccumulator = 0.0f;
    srt.finished = false;
    srt.prewarmed = false;
    srt.hasPreviousPosition = false;
    srt.outputData = ParticleJobSliceOutputData();
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleContext::UpdateParticles(const Graphics::FrameContext& ctx)
{
    N_SCOPE(UpdateParticles, Particles);

    Util::Array<ParticleRuntime>& runtimes = particleContextAllocator.GetArray<Runtime>();
    Util::Array<Util::Array<ParticleSystemRuntime>>& allSystems = particleContextAllocator.GetArray<ParticleSystems>();
    const Models::ModelContext::ModelInstance::Renderable& renderables = ModelContext::GetModelRenderables();
    const Util::Array<Graphics::GraphicsEntityId>& graphicsEntities = particleContextAllocator.GetArray<ModelContextId>();

    n_assert(allSystemsCompleteCounter == 0);
    allSystemsCompleteCounter = runtimes.Size();
    n_assert(ParticleContext::ConstantUpdateCounter == 0);

    IndexT frame = CoreGraphics::GetBufferedFrameIndex();
    IndexT i;
    for (i = 0; i < runtimes.Size(); i++)
    {
        ParticleRuntime& runtime = runtimes[i];
        Util::Array<ParticleSystemRuntime>& systems = allSystems[i];

        // the first frame, and a frame after a long one, are stepped by a frame's length at most
        Timing::Time timeDiff = ctx.time - runtime.stepTime;
        if (timeDiff < 0.0 || timeDiff > MaxStepTime)
        {
            timeDiff = ctx.frameTime;
        }
        runtime.stepTime = ctx.time;

        // an effect that is still loading has nothing to step, but its share of the counter is taken
        if (graphicsEntities[i] == Graphics::InvalidGraphicsEntityId || !runtime.playing || systems.IsEmpty())
        {
            // the sequences of the effects before this one are counting down on the job threads already
            allSystemsCompleteCounter.Decrement();
            continue;
        }

        const Models::NodeInstanceRange& stateRange = Models::ModelContext::GetModelRenderableRange(graphicsEntities[i]);
        // the emitter nodes are all roots of the effect's model, so they sit at the model's transform. It is read
        // from the model context rather than from its node transforms: those are written by the transform job,
        // which may still be running, and a new effect's nodes hold their local transforms until it has run,
        // which put its first particles at the world origin. It is looked up by the graphics entity: the model
        // context moves its last model into the slot of one that is removed, so a stored slot goes stale
        const Math::mat4 effectTransform = Models::ModelContext::GetTransform(graphicsEntities[i]);
        const float stepTime = float(timeDiff) * runtime.speed;
        runtime.time += stepTime;

        // the sequence is begun with the first step that has particles, an empty sequence would
        // never take its share of the counter
        bool sequenceBegun = false;
        for (ParticleSystemRuntime& system : systems)
        {
            renderables.nodeMeshes[stateRange.begin + system.renderableIndex] = system.meshPerFrame[frame];
            system.transform = effectTransform * system.localTransform;

            Math::vec4 emitterVelocity(0.0f);
            const Math::vec4 position = system.transform.position();
            if (system.hasPreviousPosition && timeDiff > 0.0)
            {
                emitterVelocity = (position - system.previousPosition) * float(1.0 / timeDiff);
                emitterVelocity.w = 0.0f;
            }
            system.previousPosition = position;
            system.hasPreviousPosition = true;

            if (!system.prewarmed)
            {
                system.prewarmed = true;
                ParticleContext::Prewarm(runtime, system);
            }
            if (!runtime.stopping)
            {
                ParticleContext::EmitParticles(system, stepTime, emitterVelocity);
            }
            if (system.particles.Size() == 0)
            {
                // nothing left to draw, what the last step output is stale
                system.outputData = ParticleJobSliceOutputData();
                continue;
            }
            if (!sequenceBegun)
            {
                Jobs2::JobBeginSequence(nullptr, &allSystemsCompleteCounter);
                sequenceBegun = true;
            }
            ParticleContext::RunParticleStep(runtime, system, stepTime);
        }

        if (sequenceBegun)
        {
            Jobs2::JobEndSequence();
        }
        else
        {
            // the sequences of the effects before this one are counting down on the job threads already
            allSystemsCompleteCounter.Decrement();
        }
    }

    state.numParticlesThisFrame = 0;

    if (allSystems.Size() > 0)
    {
        ParticleContext::ConstantUpdateCounter.RaceIncrement();

        // Run job to update constants, can be per-view because of the billboard flag
        Jobs2::JobDispatch(
            [
                allSystems = allSystems.Begin()
                , runtimes = runtimes.Begin()
                , models = graphicsEntities.Begin()
            ]
        (SizeT totalJobs, SizeT groupSize, IndexT groupIndex, SizeT invocationOffset)
        {
            N_SCOPE(ParticleConstantUpdate, Graphics);
            const Models::ModelContext::ModelInstance::Renderable& renderables = Models::ModelContext::GetModelRenderables();

            for (IndexT i = 0; i < groupSize; i++)
            {
                IndexT index = i + invocationOffset;
                if (index >= totalJobs)
                    return;

                const Util::Array<ParticleSystemRuntime>& systems = allSystems[index];
                if (systems.IsEmpty())
                {
                    continue;
                }
                const NodeInstanceRange& stateRange = Models::ModelContext::GetModelRenderableRange(models[index]);
                const bool hidden = runtimes[index].hidden;

                IndexT j;
                for (j = 0; j < systems.Size(); j++)
                {
                    ParticleSystemRuntime& system = systems[j];
                    const IndexT node = stateRange.begin + system.renderableIndex;
                    system.boundingBox = system.outputData.bbox;
                    if (system.outputData.numParticlesToRender > 0 && !hidden)
                    {
                        // Set the bounding box from the particle output data
                        renderables.nodeBoundingBoxes[node] = system.outputData.bbox;
                        renderables.nodeDrawModifiers[node] = Util::MakeTuple(system.outputData.numParticlesToRender, 0);

                        renderables.nodeFlags[node] = SetBits(renderables.nodeFlags[node], NodeInstanceFlags::NodeInstance_Active | NodeInstanceFlags::NodeInstance_CustomInstances);
                        Threading::Interlocked::Add(&state.numParticlesThisFrame, system.outputData.numParticlesToRender);

                        alignas (16) ::Particle::ParticleEmitterData block;
                        system.transform.store(&block.EmitterTransform[0][0]);
                        Math::vec4(system.desc->facingAxis, 0.0f).store(block.FacingAxis);
                        block.CameraFade = system.desc->viewAngleFade ? 1 : 0;
                        block.Facing = (int32_t)system.desc->facing;
                        block.DepthFade = system.desc->depthFade;
                        block.SubUVColumns = (int32_t)system.desc->subUVColumns;
                        block.SubUVRows = (int32_t)system.desc->subUVRows;
                        block.AlphaPowerMin = system.desc->alphaPower.min;
                        block.AlphaPowerMax = system.desc->alphaPower.max;
                        block.SubUVBlend = system.desc->subUVBlend && system.desc->subUVMode != Render::ParticleSubUVMode_Random ? 1 : 0;
                        block.LitAlbedo = system.desc->litAlbedo ? 1 : 0;

                        CoreGraphics::ConstantBufferOffset offset = CoreGraphics::SetConstants(block, CoreGraphics::GraphicsQueueType);
                        renderables.nodeStates[node].resourceTableOffsets[renderables.nodeStates[node].particleConstantsIndex] = offset;
                    }
                    else
                    {
                        renderables.nodeFlags[node] = UnsetBits(renderables.nodeFlags[node], NodeInstanceFlags::NodeInstance_Active);
                    }
                }
            }

        }, allSystems.Size(), 128, { &allSystemsCompleteCounter, &ModelContext::TransformsUpdateCounter }, &ParticleContext::ConstantUpdateCounter, &ParticleContext::totalCompletionEvent);
    }

    if (ParticleContext::ConstantUpdateCounter == 0)
        ParticleContext::totalCompletionEvent.Signal();
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleContext::OnPrepareView(const Graphics::ViewId view, const Graphics::FrameContext& ctx)
{
    N_SCOPE(PrepareView, Particles);
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleContext::WaitForParticleUpdates(const Graphics::FrameContext& ctx)
{
    N_SCOPE(WaitForParticleJobs, Particles);
    ParticleContext::totalCompletionEvent.Wait();

    Util::Array<Util::Array<ParticleSystemRuntime>>& allSystems = particleContextAllocator.GetArray<ParticleSystems>();
    const Util::Array<Graphics::GraphicsEntityId>& models = particleContextAllocator.GetArray<ModelContextId>();

    IndexT frame = CoreGraphics::GetBufferedFrameIndex();

    // Test if we need to realloc buffers
    if (state.numParticlesThisFrame * state.vertexSize > state.vboSizes[frame])
    {
        // Deallocate previous vertex array
        if (state.vertexAllocs[frame].size != 0)
        {
            CoreGraphics::DeallocateVertices(state.vertexAllocs[frame]);
        }

        // Allocate new vertices
        // the layout also has the corner stream, a particle's vertex is only the second stream
        state.vertexAllocs[frame] = CoreGraphics::AllocateVertices(state.numParticlesThisFrame, state.vertexSize);

        // Create new VBO for copying from CPU to GPU
        CoreGraphics::BufferCreateInfo vboInfo;
        vboInfo.name = "Particle Vertex Buffer";
        vboInfo.size = state.numParticlesThisFrame;
        vboInfo.elementSize = state.vertexSize;
        vboInfo.mode = CoreGraphics::HostLocal;
        vboInfo.usageFlags = CoreGraphics::BufferUsage::TransferSource;
        vboInfo.data = nullptr;
        vboInfo.dataSize = 0;

        // delete old if needed
        if (state.vbos[frame] != CoreGraphics::InvalidBufferId)
        {
            CoreGraphics::BufferUnmap(state.vbos[frame]);
            CoreGraphics::DestroyBuffer(state.vbos[frame]);
        }
        state.vbos[frame] = CoreGraphics::CreateBuffer(vboInfo);
        state.mappedVertices[frame] = (byte*)CoreGraphics::BufferMap(state.vbos[frame]);
        state.vboSizes[frame] = state.numParticlesThisFrame * state.vertexSize;
    }

    IndexT baseVertex = 0;

    // Get mapped CPU hosted vertices and copy to the buffer
    float* buf = (float*)state.mappedVertices[frame];
    Math::vec4 tmp;
    IndexT i;
    for (i = 0; i < allSystems.Size(); i++)
    {
        Util::Array<ParticleSystemRuntime>& systems = allSystems[i];
        if (systems.IsEmpty())
        {
            continue;
        }

        IndexT j;
        for (j = 0; j < systems.Size(); j++)
        {
            ParticleSystemRuntime& system = systems[j];
            SizeT numParticles = system.outputData.numParticlesToRender;

            // stream update vertex buffer region
            IndexT k;
            for (k = 0; k < numParticles; k++)
            {
                const Particle& particle = system.particlesToRender[k];
                particle.position.stream(buf); buf += 4;
                tmp = particle.stretchPosition;
                tmp.w = particle.particleId;
                tmp.stream(buf); buf += 4;
                particle.color.stream(buf); buf += 4;
                particle.uvMinMax.stream(buf); buf += 4;
                // the shader extends a sprite by its size each way from the center, a particle's size is the whole sprite
                tmp.set(Math::sin(particle.rotation), Math::cos(particle.rotation), particle.sizeX * 0.5f, particle.sizeY * 0.5f);
                tmp.stream(buf); buf += 4;
            }

            // Update the meshes offset for stream 1 to offset it by the allocation this frame, and the offset for this specific system
            CoreGraphics::MeshSetVertexOffset(
                system.meshPerFrame[frame],
                1,
                state.vertexAllocs[frame].offset + baseVertex * state.vertexSize
            );
            system.baseVertex = baseVertex;

            // Bump base vertex with number of particles from this system
            baseVertex += numParticles;
        }
    }

    // flush changes
    if (state.numParticlesThisFrame > 0)
        CoreGraphics::BufferFlush(state.vbos[frame]);
}

//------------------------------------------------------------------------------
/**
*/
CoreGraphics::BufferId 
ParticleContext::GetParticleIndexBuffer()
{
    return state.geometryIbo;
}

//------------------------------------------------------------------------------
/**
*/
CoreGraphics::BufferId 
ParticleContext::GetParticleVertexBuffer()
{
    return state.geometryVbo;
}

//------------------------------------------------------------------------------
/**
*/
CoreGraphics::VertexLayoutId 
ParticleContext::GetParticleVertexLayout()
{
    return state.layout;
}

//------------------------------------------------------------------------------
/**
*/
CoreGraphics::PrimitiveGroup&
ParticleContext::GetParticlePrimitiveGroup()
{
    return state.primGroup;
}

#ifndef PUBLIC_DEBUG    
//------------------------------------------------------------------------------
/**
*/
void 
ParticleContext::OnRenderDebug(uint32_t flags)
{
    CoreGraphics::ShapeRenderer* shapeRenderer = CoreGraphics::ShapeRenderer::Instance();
    const Util::Array<Util::Array<ParticleSystemRuntime>>& allSystems = particleContextAllocator.GetArray<ParticleSystems>();
    for (IndexT i = 0; i < allSystems.Size(); i++)
    {
        const Util::Array<ParticleSystemRuntime>& runtimes = allSystems[i];
        for (IndexT j = 0; j < runtimes.Size(); j++)
        {
            // for each system, make a white box
            shapeRenderer->AddWireFrameBox(runtimes[j].boundingBox, Math::vec4(1));
        }
    }
}
#endif

//------------------------------------------------------------------------------
/**
    A random direction, evenly spread over the sphere
*/
static Math::vec3
RandomDirection()
{
    const float z = Math::rand() * 2.0f - 1.0f;
    const float phi = Math::rand() * N_PI_DOUBLE;
    const float r = Math::sqrt(Math::max(0.0f, 1.0f - z * z));
    return Math::vec3(r * Math::cos(phi), z, r * Math::sin(phi));
}

//------------------------------------------------------------------------------
/**
    Two directions at right angles to a direction and to each other
*/
static void
Perpendiculars(const Math::vec3& dir, Math::vec3& outTangent, Math::vec3& outBitangent)
{
    const Math::vec3 other = Math::abs(dir.y) < 0.99f ? Math::vec3(0.0f, 1.0f, 0.0f) : Math::vec3(1.0f, 0.0f, 0.0f);
    outTangent = Math::normalize(Math::cross(dir, other));
    outBitangent = Math::cross(dir, outTangent);
}

//------------------------------------------------------------------------------
/**
    A direction at an angle off an axis, around it at random
*/
static Math::vec3
DirectionOffAxis(const Math::vec3& axis, float angle)
{
    Math::vec3 tangent, bitangent;
    Perpendiculars(axis, tangent, bitangent);
    const float phi = Math::rand() * N_PI_DOUBLE;
    return axis * Math::cos(angle) + (tangent * Math::cos(phi) + bitangent * Math::sin(phi)) * Math::sin(angle);
}

//------------------------------------------------------------------------------
/**
*/
static float
Pick(const ValueRange& range)
{
    return Math::lerp(range.min, range.max, Math::rand());
}

//------------------------------------------------------------------------------
/**
    Where a particle starts in the emitter's space, and the shape's normal there
*/
static void
SampleShape(const EmitterDesc& desc, Math::vec3& outPosition, Math::vec3& outNormal)
{
    const Math::vec3& size = desc.shapeSize;
    outPosition = Math::vec3(0.0f);
    outNormal = Math::vec3(0.0f, 1.0f, 0.0f);
    switch (desc.shape)
    {
        case Render::ParticleShape_Sphere:
        {
            outNormal = RandomDirection();
            const float radius = desc.surfaceOnly ? size.x : size.x * powf(Math::rand(), 1.0f / 3.0f);
            outPosition = outNormal * radius;
            break;
        }
        case Render::ParticleShape_Box:
        {
            const Math::vec3 half = size * 0.5f;
            outPosition = Math::vec3(
                Math::lerp(-half.x, half.x, Math::rand()),
                Math::lerp(-half.y, half.y, Math::rand()),
                Math::lerp(-half.z, half.z, Math::rand()));
            if (desc.surfaceOnly)
            {
                // a face picked by its area, its sign at random
                const float areaX = size.y * size.z, areaY = size.x * size.z, areaZ = size.x * size.y;
                const float pick = Math::rand() * (areaX + areaY + areaZ);
                const float side = Math::rand() < 0.5f ? -1.0f : 1.0f;
                if (pick < areaX)
                {
                    outPosition.x = half.x * side;
                    outNormal = Math::vec3(side, 0.0f, 0.0f);
                }
                else if (pick < areaX + areaY)
                {
                    outPosition.y = half.y * side;
                    outNormal = Math::vec3(0.0f, side, 0.0f);
                }
                else
                {
                    outPosition.z = half.z * side;
                    outNormal = Math::vec3(0.0f, 0.0f, side);
                }
            }
            else if (Math::length(outPosition) > N_TINY)
            {
                outNormal = Math::normalize(outPosition);
            }
            break;
        }
        case Render::ParticleShape_Cylinder:
        {
            // around the y axis, centered on the emitter
            const float phi = Math::rand() * N_PI_DOUBLE;
            const Math::vec3 radial(Math::cos(phi), 0.0f, Math::sin(phi));
            const float radius = desc.surfaceOnly ? size.x : size.x * Math::sqrt(Math::rand());
            outPosition = radial * radius + Math::vec3(0.0f, (Math::rand() - 0.5f) * size.y, 0.0f);
            outNormal = radial;
            break;
        }
        case Render::ParticleShape_Cone:
        {
            // the tip at the emitter, opening up the y axis to the radius at the height
            const float height = size.y * (desc.surfaceOnly ? Math::sqrt(Math::rand()) : powf(Math::rand(), 1.0f / 3.0f));
            const float maxRadius = size.y > N_TINY ? size.x * height / size.y : size.x;
            const float radius = desc.surfaceOnly ? maxRadius : maxRadius * Math::sqrt(Math::rand());
            const float phi = Math::rand() * N_PI_DOUBLE;
            outPosition = Math::vec3(Math::cos(phi) * radius, height, Math::sin(phi) * radius);
            if (Math::length(outPosition) > N_TINY)
            {
                outNormal = Math::normalize(outPosition);
            }
            break;
        }
        case Render::ParticleShape_Point:
        case Render::ParticleShape_Mesh:
        default:
            break;
    }
}

//------------------------------------------------------------------------------
/**
    Emissions are walked through the step in pieces that end where a loop does, so a burst fires
    in the loop it belongs to and the spawn rate is read where the time is.
*/
void
ParticleContext::EmitParticles(ParticleSystemRuntime& srt, float stepTime, const Math::vec4& emitterVelocity)
{
    N_SCOPE(EmitParticles, Particles);
    const EmitterDesc& desc = *srt.desc;

    float remaining = stepTime;
    while (remaining > 0.0f && !srt.finished)
    {
        if (srt.emitterTime < desc.startDelay)
        {
            const float wait = Math::min(remaining, desc.startDelay - srt.emitterTime);
            srt.emitterTime += wait;
            remaining -= wait;
            continue;
        }

        const float loopTime = srt.emitterTime - desc.startDelay - float(srt.loop) * desc.duration;
        if (loopTime >= desc.duration)
        {
            srt.loop++;
            srt.nextBurst = 0;
            srt.finished = !desc.looping;
            continue;
        }
        const float piece = Math::min(remaining, desc.duration - loopTime);
        const float pieceEnd = loopTime + piece;

        while (srt.nextBurst < desc.bursts.Size() && desc.bursts[srt.nextBurst].time < pieceEnd)
        {
            const EmitterBurst& burst = desc.bursts[srt.nextBurst++];
            const uint count = burst.countMin + uint(Math::rand() * float(burst.countMax - burst.countMin + 1) * 0.9999f);
            for (uint i = 0; i < count; i++)
            {
                ParticleContext::EmitParticle(srt, 0.0f, emitterVelocity);
            }
        }

        const float rate = EmitterDescSpawnRate(desc, (loopTime + piece * 0.5f) / desc.duration);
        srt.spawnAccumulator += rate * piece;
        const uint count = uint(srt.spawnAccumulator);
        srt.spawnAccumulator -= float(count);
        for (uint i = 0; i < count; i++)
        {
            ParticleContext::EmitParticle(srt, 0.0f, emitterVelocity);
        }

        srt.emitterTime += piece;
        remaining -= piece;
    }
}

//------------------------------------------------------------------------------
/**
    A particle starts with values picked from the emitter's ranges, at a place on its shape, and
    is moved into the world by the emitter's transform
*/
void
ParticleContext::EmitParticle(ParticleSystemRuntime& srt, float initialAge, const Math::vec4& emitterVelocity)
{
    const EmitterDesc& desc = *srt.desc;

    Math::vec3 localPosition, normal;
    SampleShape(desc, localPosition, normal);

    Math::vec3 localVelocity(0.0f);
    switch (desc.velocityMode)
    {
        case Render::ParticleVelocityMode_Normal:
            localVelocity = DirectionOffAxis(normal, Pick(desc.spread)) * Pick(desc.speed);
            break;
        case Render::ParticleVelocityMode_Cone:
        {
            // evenly over the cone's cap
            const float cosAngle = Math::lerp(1.0f, Math::cos(desc.coneAngle), Math::rand());
            localVelocity = DirectionOffAxis(desc.velocityAxis, Math::acos(Math::clamp(cosAngle, -1.0f, 1.0f))) * Pick(desc.speed);
            break;
        }
        case Render::ParticleVelocityMode_Vector:
            localVelocity = Math::vec3(
                Math::lerp(desc.velocityMin.x, desc.velocityMax.x, Math::rand()),
                Math::lerp(desc.velocityMin.y, desc.velocityMax.y, Math::rand()),
                Math::lerp(desc.velocityMin.z, desc.velocityMax.z, Math::rand()));
            break;
        default:
            break;
    }
    // particles move away from the shape's center the faster the farther out they start
    localVelocity += localPosition * desc.shapeVelocity;

    Particle particle;
    particle.position = srt.transform * Math::vec4(localPosition, 1.0f);
    particle.stretchPosition = particle.position;
    particle.velocity = srt.transform * Math::vec4(localVelocity, 0.0f) + emitterVelocity * desc.inheritVelocity;
    particle.velocity.w = 0.0f;
    particle.uvMinMax = Math::vec4(0.0f, 0.0f, 1.0f, 1.0f);

    const float colorPick = Math::rand();
    particle.startColor = Math::lerp(desc.colorMin, desc.colorMax, colorPick);
    particle.color = particle.startColor;

    const float sizePick = Math::rand();
    particle.startSizeX = Math::lerp(desc.sizeMin.x, desc.sizeMax.x, sizePick);
    particle.startSizeY = Math::lerp(desc.sizeMin.y, desc.sizeMax.y, desc.uniformSize ? sizePick : Math::rand());
    particle.sizeX = particle.startSizeX;
    particle.sizeY = particle.startSizeY;

    particle.rotation = Pick(desc.rotationStart);
    particle.rotationRate = Pick(desc.rotationRate);
    particle.mass = Pick(desc.mass);

    const float lifetime = Math::max(Pick(desc.lifetime), 0.001f);
    particle.oneDivLifeTime = 1.0f / lifetime;
    particle.age = initialAge;
    particle.relAge = initialAge * particle.oneDivLifeTime;

    const float numFrames = float(desc.subUVColumns * desc.subUVRows);
    particle.startFrame = desc.subUVMode == Render::ParticleSubUVMode_Random ? floorf(Math::rand() * numFrames * 0.9999f) : 0.0f;
    particle.particleId = float(srt.emissionCounter++ & 0xFFFF);

    srt.particles.Add(particle);
}

//------------------------------------------------------------------------------
/**
*/
ParticleJobUniformData
ParticleContext::StepUniforms(const ParticleRuntime& rt, const ParticleSystemRuntime& srt)
{
    const EmitterDesc& desc = *srt.desc;
    ParticleJobUniformData uniforms;
    uniforms.desc = srt.desc;
    uniforms.attractor = srt.transform * Math::vec4(desc.attractor, 1.0f);
    uniforms.vortexAxis = Math::normalize3(srt.transform * Math::vec4(desc.vortexAxis, 0.0f));
    uniforms.vortexCenter = srt.transform.position();
    uniforms.time = rt.time;
    return uniforms;
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleContext::RunParticleStep(const ParticleRuntime& rt, ParticleSystemRuntime& srt, float stepTime)
{
    N_SCOPE(RunParticleStep, Particles);

    // the caller steps only systems that have particles, inside the frame's job sequence
    n_assert(srt.particles.Size() > 0);
    n_assert(srt.particles.GetBuffer());

    Jobs2::JobAppendSequence(
        [
            inputParticles = srt.particles.GetBuffer(),
            outputParticles = srt.particles.GetBuffer(),
            livingParticles = srt.particlesToRender.Begin(),
            output = &srt.outputData,
            uniformData = ParticleContext::StepUniforms(rt, srt),
            stepTime,
            numParticles = srt.particles.Size()
        ]
        (SizeT totalJobs, SizeT groupSize, IndexT groupIndex, SizeT invocationOffset)
    {
        N_SCOPE(ParticleStepJob, Graphics);
        n_assert(totalJobs == 1); // Assert we only have one particle system per job execution

        output->numLivingParticles = 0;
        output->numParticlesToRender = 0;
        output->bbox = Math::bbox();

        JobStep(&uniformData, stepTime, numParticles, inputParticles, outputParticles, livingParticles, output);
    }, 1);
}

//------------------------------------------------------------------------------
/**
    The prewarm is run in coarse steps on the calling thread, so the emitter is in full swing when
    it is first drawn. A one-shot emitter keeps its clock: the prewarm only adds particles, and the
    whole emission still plays once it is seen, as the old Nebula's precalc time did. Otherwise a
    prewarm as long as the emission would finish it before its first frame.
*/
void
ParticleContext::Prewarm(const ParticleRuntime& rt, ParticleSystemRuntime& srt)
{
    const float emitterTime = srt.emitterTime;
    const uint loop = srt.loop;
    const IndexT nextBurst = srt.nextBurst;
    const float spawnAccumulator = srt.spawnAccumulator;

    float remaining = srt.desc->prewarm;
    const Math::vec4 still(0.0f);
    while (remaining > 0.0f)
    {
        const float step = Math::min(remaining, PrewarmStepTime);
        ParticleContext::EmitParticles(srt, step, still);
        if (srt.particles.Size() > 0)
        {
            ParticleJobUniformData uniforms = ParticleContext::StepUniforms(rt, srt);
            srt.outputData = ParticleJobSliceOutputData();
            JobStep(&uniforms, step, srt.particles.Size(), srt.particles.GetBuffer(), srt.particles.GetBuffer(), srt.particlesToRender.Begin(), &srt.outputData);
        }
        remaining -= step;
    }

    if (!srt.desc->looping)
    {
        srt.emitterTime = emitterTime;
        srt.loop = loop;
        srt.nextBurst = nextBurst;
        srt.spawnAccumulator = spawnAccumulator;
        srt.finished = false;
    }
}

} // namespace Particles
