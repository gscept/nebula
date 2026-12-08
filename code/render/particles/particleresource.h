#pragma once
//------------------------------------------------------------------------------
/**
    A ParticleResource is a loaded particle effect: per emitter its description, where it sits in
    the effect and its material.

    An effect is replaced while the editor edits it, and when its file is loaded again. The new one
    is made from a buffer right away, and swapped in at the start of the next frame, when nothing
    reads the old one, and the effect's instances are set up again with it.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "coregraphics/config.h"
#include "resources/resourceid.h"
#include "ids/id.h"
#include "ids/idallocator.h"
#include "math/mat4.h"
#include "util/stringatom.h"
#include "particles/emitterdesc.h"
#include <functional>

namespace Particles
{

RESOURCE_ID_TYPE(ParticleResourceId);

struct ParticleEmitters
{
    Util::Array<Util::StringAtom> name;
    Util::Array<Resources::ResourceId> materials;
    /// where each emitter sits in the effect
    Util::Array<Math::mat4> transform;
    Util::Array<EmitterDesc> descs;
};

/// the emitters of a loaded effect
const ParticleEmitters& ParticleResourceGetEmitters(const ParticleResourceId id);
/// make the emitters of an effect file, loading their materials with the tag. Returns false and says why for a buffer that is not an effect
bool ParticleEmittersSetup(ParticleEmitters& out, const void* buffer, SizeT size, const Util::StringAtom& tag, Util::String& outError);
/// let go of the materials the emitters loaded
void ParticleEmittersDiscard(ParticleEmitters& emitters);

/// replace a loaded effect with the one in the buffer from the next frame on, loading its materials with the tag. Returns false and says why for a buffer that is not an effect
bool ParticleResourceReplace(const Resources::ResourceId id, const void* buffer, SizeT size, const Util::StringAtom& tag, Util::String& outError);
/// swap in the effects that were replaced, calling back for each with the emitters it had, so its instances move to the new ones
void ParticleResourceApplyReplacements(const std::function<void(const Resources::ResourceId, const ParticleEmitters&)>& replaced);

enum
{
    ParticleResource_Emitters
};

typedef Ids::IdAllocatorSafe<
    0xFFFF,
    ParticleEmitters
> ParticleResourceAllocator;
extern ParticleResourceAllocator particleResourceAllocator;

} // namespace Particles
