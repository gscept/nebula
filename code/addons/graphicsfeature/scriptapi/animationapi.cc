//------------------------------------------------------------------------------
//  animationapi.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "animationapi.h"
#include "game/world.h"
#include "graphicsfeature/components/model.h"
#include "characters/charactercontext.h"
#include "coreanimation/animclip.h"

namespace GraphicsFeature
{
namespace ScriptApi
{

//------------------------------------------------------------------------------
/**
    The graphics entity of the entity's model, if it is a character
*/
static bool
CharacterOf(uint64_t entity, Graphics::GraphicsEntityId& outId)
{
    const Game::Entity e = Game::Entity::FromId(entity);
    Game::World* world = Game::GetWorld(e.world);
    if (world == nullptr || !world->IsValid(e) || !world->HasComponent<ModelRuntime>(e))
    {
        return false;
    }
    outId = (Graphics::GraphicsEntityId)world->GetComponent<ModelRuntime>(e).graphicsEntityId;
    return outId != Graphics::InvalidGraphicsEntityId && Characters::CharacterContext::IsEntityRegistered(outId);
}

//------------------------------------------------------------------------------
/**
*/
bool
Anim_PlayClip(uint64_t entity, const char* clip, int track, int mode, int loopCount, float fadeIn, float fadeOut, float timeFactor)
{
    Graphics::GraphicsEntityId id;
    if (!CharacterOf(entity, id))
    {
        return false;
    }
    const IndexT clipIndex = Characters::CharacterContext::GetClipIndex(id, clip);
    if (clipIndex == InvalidIndex)
    {
        return false;
    }
    return Characters::CharacterContext::PlayClip(id, nullptr, clipIndex, track, (Characters::EnqueueMode)mode,
        1.0f, loopCount, 0.0f, fadeIn, fadeOut, 0.0f, timeFactor);
}

//------------------------------------------------------------------------------
/**
*/
void
Anim_StopTrack(uint64_t entity, int track, float fadeOut)
{
    Graphics::GraphicsEntityId id;
    if (CharacterOf(entity, id))
    {
        Characters::CharacterContext::StopTrack(id, track, fadeOut);
    }
}

//------------------------------------------------------------------------------
/**
*/
float
Anim_GetClipDuration(uint64_t entity, const char* clip)
{
    Graphics::GraphicsEntityId id;
    if (!CharacterOf(entity, id))
    {
        return -1.0f;
    }
    Util::FixedArray<CoreAnimation::AnimClip> clips;
    Characters::CharacterContext::QueryClips(id, clips);
    const Util::StringAtom name(clip);
    for (const CoreAnimation::AnimClip& c : clips)
    {
        if (c.GetName() == name)
        {
            return (float)Timing::TicksToSeconds(c.duration);
        }
    }
    return -1.0f;
}

//------------------------------------------------------------------------------
/**
*/
bool
Anim_IsCharacter(uint64_t entity)
{
    Graphics::GraphicsEntityId id;
    return CharacterOf(entity, id);
}

//------------------------------------------------------------------------------
/**
*/
int
Anim_GetFiredEvents(uint64_t entity, char* buffer, int bufferSize)
{
    Graphics::GraphicsEntityId id;
    if (!CharacterOf(entity, id))
    {
        return 0;
    }
    Util::String names;
    for (const Characters::CharacterContext::FiredEvent& fired : Characters::CharacterContext::GetFiredEvents(id))
    {
        if (!names.IsEmpty())
        {
            names.Append("\n");
        }
        names.Append(fired.event.name.Value());
    }
    const int length = names.Length();
    if (buffer != nullptr && bufferSize > 0)
    {
        const int copy = Math::min(length, bufferSize - 1);
        memcpy(buffer, names.AsCharPtr(), copy);
        buffer[copy] = 0;
    }
    return length;
}

} // namespace ScriptApi
} // namespace GraphicsFeature
