//------------------------------------------------------------------------------
//  @file particleresource.cc
//  @copyright (C) 2022-2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "particleresource.h"
#include "resources/resourceserver.h"
#include "io/path.h"
#include "flatbuffers/flatbuffers.h"

namespace Particles
{

ParticleResourceAllocator particleResourceAllocator;

/// the material an emitter without one is drawn with
static const char* const DefaultParticleMaterial = "system:particle_unlit:mat";

/// an effect that was replaced, swapped in at the start of the next frame
struct PendingRebuild
{
    Resources::ResourceId id;
    ParticleEmitters emitters;
};
static Util::Array<PendingRebuild> pendingReplacements;

//------------------------------------------------------------------------------
/**
*/
const ParticleEmitters&
ParticleResourceGetEmitters(const ParticleResourceId id)
{
    return particleResourceAllocator.Get<ParticleResource_Emitters>(id.id);
}

//------------------------------------------------------------------------------
/**
*/
bool
ParticleEmittersSetup(ParticleEmitters& out, const void* buffer, SizeT size, const Util::StringAtom& tag, Util::String& outError)
{
    const uint8_t* data = static_cast<const uint8_t*>(buffer);
    if (size < 8 || !Render::ParticleResourceBufferHasIdentifier(data))
    {
        outError = "not a particle effect";
        return false;
    }
    flatbuffers::Verifier verifier(data, size);
    if (!Render::VerifyParticleResourceBuffer(verifier))
    {
        outError = "the particle effect is damaged";
        return false;
    }

    out = ParticleEmitters();
    const Render::ParticleResource* resource = Render::GetParticleResource(data);
    if (resource->emitters() == nullptr)
    {
        return true;
    }
    for (const Render::ParticleEmitter* emitter : *resource->emitters())
    {
        out.name.Append(emitter->name() != nullptr ? emitter->name()->c_str() : "emitter");

        Math::vec3 position(0.0f);
        Math::quat rotation;
        if (emitter->translation() != nullptr)
        {
            position = Math::vec3(emitter->translation()->x(), emitter->translation()->y(), emitter->translation()->z());
        }
        if (emitter->rotation() != nullptr)
        {
            rotation = Math::quat(emitter->rotation()->x(), emitter->rotation()->y(), emitter->rotation()->z(), emitter->rotation()->w());
        }
        out.transform.Append(Math::trs(position, rotation, Math::vec3(1.0f)));

        // the instance is set up as soon as the effect is, so what it draws with has to be there
        const Util::String material = emitter->material() != nullptr && emitter->material()->size() > 0
            ? Util::String(emitter->material()->c_str())
            : Util::String(DefaultParticleMaterial);
        out.materials.Append(Resources::CreateResource(IO::Path::Parse(material), tag, nullptr, nullptr, { .immediate = true, .stream = false }));

        if (emitter->shape() == Render::ParticleShape_Mesh)
        {
            // the meshes share their vertex buffers with every other mesh, reading one back is not done yet
            n_warning("Particle emitter '%s' emits from a mesh, which is not supported yet, it emits from a point\n", out.name.Back().Value());
        }

        EmitterDesc& desc = out.descs.Emplace();
        EmitterDescSetup(desc, emitter);
    }
    return true;
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleEmittersDiscard(ParticleEmitters& emitters)
{
    for (const Resources::ResourceId& material : emitters.materials)
    {
        if (material != Resources::InvalidResourceId)
        {
            Resources::DiscardResource(material);
        }
    }
    emitters = ParticleEmitters();
}

//------------------------------------------------------------------------------
/**
    The editor edits, and a file is loaded again, while the frame's particle jobs read the effect,
    so the new one waits
*/
bool
ParticleResourceReplace(const Resources::ResourceId id, const void* buffer, SizeT size, const Util::StringAtom& tag, Util::String& outError)
{
    ParticleEmitters emitters;
    if (!ParticleEmittersSetup(emitters, buffer, size, tag, outError))
    {
        return false;
    }
    for (IndexT i = 0; i < pendingReplacements.Size(); i++)
    {
        if (pendingReplacements[i].id == id)
        {
            // a replacement that was not swapped in yet is replaced by the newer one
            ParticleEmittersDiscard(pendingReplacements[i].emitters);
            pendingReplacements[i].emitters = std::move(emitters);
            return true;
        }
    }
    PendingRebuild& pending = pendingReplacements.Emplace();
    pending.id = id;
    pending.emitters = std::move(emitters);
    return true;
}

//------------------------------------------------------------------------------
/**
    The old emitters are let go of after the instances moved to the new ones, so the materials both
    use stay loaded
*/
void
ParticleResourceApplyReplacements(const std::function<void(const Resources::ResourceId, const ParticleEmitters&)>& replaced)
{
    for (PendingRebuild& pending : pendingReplacements)
    {
        ParticleEmitters& current = particleResourceAllocator.Get<ParticleResource_Emitters>(ParticleResourceId(pending.id).id);
        ParticleEmitters old = std::move(current);
        current = std::move(pending.emitters);
        replaced(pending.id, old);
        ParticleEmittersDiscard(old);
    }
    pendingReplacements.Clear();
}

} // namespace Particles
