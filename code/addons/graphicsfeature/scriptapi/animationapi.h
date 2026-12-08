#pragma once
//------------------------------------------------------------------------------
/**
    GraphicsFeature::ScriptApi

    The script facing side of character animation: playing the clips of an entity's Model, and the clip events
    it fired.

    Compiled as an object library the app puts into its executable, like the physics feature's script api, so
    [DllImport("__Internal")] finds the entry points.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "core/types.h"
#include "nsharp/nsconfig.h"

namespace GraphicsFeature
{
namespace ScriptApi
{

/// play a clip of the entity's model on a track. mode is Characters::EnqueueMode (0 append, 1 replace, 2 ignore if
/// the same clip plays), loopCount 0 loops forever, fades in seconds. False if the model has no such clip or
/// isn't a character yet
NEBULA_EXPORT bool Anim_PlayClip(uint64_t entity, const char* clip, int track, int mode, int loopCount, float fadeIn, float fadeOut, float timeFactor);
/// stop the clips on a track
NEBULA_EXPORT void Anim_StopTrack(uint64_t entity, int track, float fadeOut);
/// the length of a clip in seconds, -1 if the model has no such clip
NEBULA_EXPORT float Anim_GetClipDuration(uint64_t entity, const char* clip);
/// whether the entity's model is a character whose clips can be played
NEBULA_EXPORT bool Anim_IsCharacter(uint64_t entity);
/// the clip events the character fired in the last animation update, their names separated by '\n'. Returns the
/// number of bytes the names need, which may be more than bufferSize
NEBULA_EXPORT int Anim_GetFiredEvents(uint64_t entity, char* buffer, int bufferSize);

} // namespace ScriptApi
} // namespace GraphicsFeature
