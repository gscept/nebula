#pragma once
//------------------------------------------------------------------------------
/**
    AudioFeature::ScriptApi

    The script facing side of the audio device: loading clips, playing them flat (music, UI) or at a point in
    the world, and the listener. Clips are wav, ogg, mp3 or flac files, loaded by path (assigns like proj:
    resolve). A clip and a playing instance cross the boundary as their 32 bit ids; an instance that has
    finished is simply not playing anymore, calls on it do nothing.

    Compiled as an object library the app puts into its executable, like the graphics feature's script api.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "core/types.h"
#include "nsharp/nsconfig.h"

namespace AudioFeature
{
namespace ScriptApi
{

/// load a clip once (later calls return the same id), or stream it from disk while it plays, returns 0xFFFFFFFF if it doesn't load
NEBULA_EXPORT uint Audio_LoadClip(const char* path, bool stream);
/// play a clip without position, pan -1 (left) to 1 (right), returns the instance
NEBULA_EXPORT uint Audio_Play(uint clip, float volume, float pan, bool loop);
/// play a clip at a point, fading linearly from its full volume at minDistance to silence at maxDistance
NEBULA_EXPORT uint Audio_PlaySpatial(uint clip, float volume, float x, float y, float z, float minDistance, float maxDistance, bool loop);
/// stop an instance
NEBULA_EXPORT void Audio_Stop(uint instance);
/// check if an instance still plays
NEBULA_EXPORT bool Audio_IsPlaying(uint instance);
/// move a spatial instance
NEBULA_EXPORT void Audio_SetPosition(uint instance, float x, float y, float z);
/// change an instance's volume
NEBULA_EXPORT void Audio_SetVolume(uint instance, float volume);
/// change the speed an instance plays at and with it its pitch, 1 is as recorded
NEBULA_EXPORT void Audio_SetPitch(uint instance, float pitch);
/// place the listener (usually the camera): its position, the direction it faces and its up
NEBULA_EXPORT void Audio_SetListener(float x, float y, float z, float forwardX, float forwardY, float forwardZ, float upX, float upY, float upZ);
/// the volume everything is mixed at
NEBULA_EXPORT void Audio_SetGlobalVolume(float volume);

} // namespace ScriptApi
} // namespace AudioFeature
