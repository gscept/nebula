#pragma once
//------------------------------------------------------------------------------
/**
    @class Particles::ParticleContext

    Plays particle effects. An entity is given an effect, and once that is loaded it is registered
    with the model context, a node per emitter, so the emitters are drawn and culled like a model's
    nodes, and moved by the model's transform.

    Each frame the emitters emit on the main thread and step their particles in jobs, then the
    particles are written into the frame's vertices as sprites. Every emitter has its own clock, so
    it starts after its delay, loops over its duration and fires its bursts on its own.

    An effect the editor changed is swapped in at the start of a frame, by ApplyChanges, before
    anything reads it, and the instances of it are set up again.

    @copyright
    (C) 2018-2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "graphics/graphicscontext.h"
#include "models/model.h"
#include "models/nodes/modelnode.h"
#include "particleresource.h"
#include "jobs/jobs.h"
#include "jobs2/jobs2.h"
#include "util/ringbuffer.h"
#include "particle.h"
#include "io/path.h"
namespace Particles
{

class ParticleContext : public Graphics::GraphicsContext
{
    __DeclareContext();
public:

    enum PlayMode
    {
        RestartIfPlaying,
        IgnoreIfPlaying
    };

    /// constructor
    ParticleContext();
    /// destructor
    virtual ~ParticleContext();

    /// create particle context
    static void Create();

    /// load an effect for the entity. Once it is loaded the entity is registered with the model and
    /// visibility contexts, at the given world transform
    static void Setup(
        const Graphics::GraphicsEntityId id
        , const IO::Path& particleResource
        , Graphics::StageMask stageMask = Graphics::ALL_STAGE_MASK
        , const Math::mat4& transform = Math::mat4()
    );

    /// show particle based on index fetched from GetParticleId
    static void ShowParticle(const Graphics::GraphicsEntityId id);
    /// hide particle
    static void HideParticle(const Graphics::GraphicsEntityId id);

    /// start playing the effect, from its start
    static void Play(const Graphics::GraphicsEntityId id, const PlayMode mode);
    /// stop emitting, the particles that are out live on
    static void Stop(const Graphics::GraphicsEntityId id);
    /// how fast the effect plays, 1 in real time and 0 holds it
    static void SetSpeed(const Graphics::GraphicsEntityId id, float speed);
    /// the particles drawn of the effect in the last frame
    static SizeT GetNumParticles(const Graphics::GraphicsEntityId id);
    /// true once the effect is loaded and the entity set up with it
    static bool IsReady(const Graphics::GraphicsEntityId id);
    /// the stages the effect is drawn in
    static void SetStageMask(const Graphics::GraphicsEntityId id, Graphics::StageMask stageMask);

    /// swap in effects that were replaced and move their instances to them, before the frame's work starts
    static void ApplyChanges(const Graphics::FrameContext& ctx);
    /// start particle updating when frame starts
    static void UpdateParticles(const Graphics::FrameContext& ctx);
    /// prepare particles for current view
    static void OnPrepareView(const Graphics::ViewId view, const Graphics::FrameContext& ctx);
    /// stop particle updating when frame ends
    static void WaitForParticleUpdates(const Graphics::FrameContext& ctx);

    /// get the shared particle index buffer
    static CoreGraphics::BufferId GetParticleIndexBuffer();
    /// get the shared vertex buffer
    static CoreGraphics::BufferId GetParticleVertexBuffer();
    /// get the shared vertex layout
    static CoreGraphics::VertexLayoutId GetParticleVertexLayout();
    /// get the shared primitive group
    static CoreGraphics::PrimitiveGroup& GetParticlePrimitiveGroup();

#ifndef PUBLIC_DEBUG
    /// debug rendering
    static void OnRenderDebug(uint32_t flags);
#endif

    static Threading::Interlocked::AtomicCounter ConstantUpdateCounter;
    static Threading::Event totalCompletionEvent;
private:

    /// the effect's state
    struct ParticleRuntime
    {
        /// the frame time the effect was last stepped to
        Timing::Time stepTime = 0.0;
        /// seconds the effect has played, at its speed
        float time = 0.0f;
        float speed = 1.0f;
        bool playing = false;
        bool stopping = false;
        bool hidden = false;
    };

    /// an emitter of the effect
    struct ParticleSystemRuntime
    {
        const EmitterDesc* desc = nullptr;
        uint32_t renderableIndex = 0;
        Util::RingBuffer<Particle> particles;
        Util::Array<Particle> particlesToRender;
        /// the world transform of the emitter, the entity's transform times the emitter's own
        Math::mat4 transform;
        /// where the emitter sits in the effect
        Math::mat4 localTransform;
        /// where the emitter was the frame before, for the velocity particles inherit
        Math::vec4 previousPosition;
        bool hasPreviousPosition = false;
        Math::bbox boundingBox;

        // the emitter's clock
        /// seconds since the emitter started, the delay included
        float emitterTime = 0.0f;
        /// the loops it went through
        uint loop = 0;
        /// the next burst of the loop
        IndexT nextBurst = 0;
        /// the part of a particle the spawn rate has built up
        float spawnAccumulator = 0.0f;
        bool finished = false;
        bool prewarmed = false;
        uint emissionCounter = 0;

        ParticleJobSliceOutputData outputData;
        Util::FixedArray<CoreGraphics::MeshId> meshPerFrame;
        uint32_t baseVertex = 0;
    };

    enum
    {
        ParticleResource,
        ParticleSystems,
        ModelId,
        Runtime,
        ModelContextId,
        Stages
    };
    typedef Ids::IdAllocator<
        Resources::ResourceId,
        Util::Array<ParticleSystemRuntime>,
        Graphics::ContextEntityId,
        ParticleRuntime,
        Graphics::GraphicsEntityId,
        Graphics::StageMask
    > ParticleContextAllocator;
    static ParticleContextAllocator particleContextAllocator;

    /// register the entity with the model and visibility contexts, a node per emitter of its effect
    static void SetupSystems(const Graphics::GraphicsEntityId id, const Math::mat4& transform);
    /// take the entity out of the model and visibility contexts and let go of its emitters
    static void DiscardSystems(const Graphics::GraphicsEntityId id);
    /// start an emitter's clock over
    static void ResetSystem(ParticleSystemRuntime& srt);
    /// emit what an emitter emits in a time step
    static void EmitParticles(ParticleSystemRuntime& srt, float stepTime, const Math::vec4& emitterVelocity);
    /// emit one particle
    static void EmitParticle(ParticleSystemRuntime& srt, float initialAge, const Math::vec4& emitterVelocity);
    /// what the particle step of an emitter needs
    static ParticleJobUniformData StepUniforms(const ParticleRuntime& rt, const ParticleSystemRuntime& srt);
    /// queue a job stepping an emitter's particles in the frame's sequence
    static void RunParticleStep(const ParticleRuntime& rt, ParticleSystemRuntime& srt, float stepTime);
    /// run the emitter's prewarm time at once, before its first frame
    static void Prewarm(const ParticleRuntime& rt, ParticleSystemRuntime& srt);

    /// allocate a new slice for this context
    static Graphics::ContextEntityId Alloc();
    /// deallocate a slice
    static void Dealloc(Graphics::ContextEntityId id);
};

//------------------------------------------------------------------------------
/**
*/
inline
Graphics::ContextEntityId
ParticleContext::Alloc()
{
    return particleContextAllocator.Alloc();
}

} // namespace Particles
