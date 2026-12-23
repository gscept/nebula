//------------------------------------------------------------------------------
//  audioapi.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "audioapi.h"
#include "audio/audiodevice.h"

namespace AudioFeature
{
namespace ScriptApi
{

namespace
{
// SoLoud's linear distance model
const uint LinearDistance = 2;

bool
Ready()
{
    return Audio::AudioDevice::HasInstance();
}
}

//------------------------------------------------------------------------------
/**
*/
uint
Audio_LoadClip(const char* path, bool stream)
{
    if (!Ready() || path == nullptr)
    {
        return 0xFFFFFFFF;
    }
    return Audio::AudioDevice::Instance()->LoadClip(Resources::ResourceName(path), stream).id;
}

//------------------------------------------------------------------------------
/**
*/
uint
Audio_Play(uint clip, float volume, float pan, bool loop)
{
    if (!Ready() || clip == 0xFFFFFFFF)
    {
        return 0;
    }
    return Audio::AudioDevice::Instance()->Play(Audio::ClipId(clip), volume, pan, loop).id;
}

//------------------------------------------------------------------------------
/**
*/
uint
Audio_PlaySpatial(uint clip, float volume, float x, float y, float z, float minDistance, float maxDistance, bool loop)
{
    if (!Ready() || clip == 0xFFFFFFFF)
    {
        return 0;
    }
    Audio::AudioDevice* device = Audio::AudioDevice::Instance();
    const Audio::ClipInstanceId instance = device->PlaySpatial(Audio::ClipId(clip), volume, Math::vec3(x, y, z), Math::vec3(0.0f), minDistance, maxDistance, loop);
    device->SetAttenuation(instance, LinearDistance, 1.0f);
    return instance.id;
}

//------------------------------------------------------------------------------
/**
*/
void
Audio_Stop(uint instance)
{
    if (Ready())
    {
        Audio::AudioDevice::Instance()->StopInstance(Audio::ClipInstanceId(instance));
    }
}

//------------------------------------------------------------------------------
/**
*/
bool
Audio_IsPlaying(uint instance)
{
    return Ready() && Audio::AudioDevice::Instance()->IsValid(Audio::ClipInstanceId(instance));
}

//------------------------------------------------------------------------------
/**
*/
void
Audio_SetPosition(uint instance, float x, float y, float z)
{
    if (Ready())
    {
        Audio::AudioDevice::Instance()->UpdatePosition(Audio::ClipInstanceId(instance), Math::point(x, y, z));
    }
}

//------------------------------------------------------------------------------
/**
*/
void
Audio_SetVolume(uint instance, float volume)
{
    if (Ready())
    {
        Audio::AudioDevice::Instance()->SetVolume(Audio::ClipInstanceId(instance), volume);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
Audio_SetPitch(uint instance, float pitch)
{
    if (Ready() && pitch > 0.0f)
    {
        Audio::AudioDevice::Instance()->SetPitch(Audio::ClipInstanceId(instance), pitch);
    }
}

//------------------------------------------------------------------------------
/**
    SetListenerTransform takes a camera like transform: it faces along -z
*/
void
Audio_SetListener(float x, float y, float z, float forwardX, float forwardY, float forwardZ, float upX, float upY, float upZ)
{
    if (!Ready())
    {
        return;
    }
    const Math::vec3 back = -Math::normalize(Math::vec3(forwardX, forwardY, forwardZ));
    const Math::vec3 right = Math::normalize(Math::cross(Math::vec3(upX, upY, upZ), back));
    const Math::vec3 up = Math::cross(back, right);
    Math::mat4 transform;
    transform.x_axis() = Math::vec4(right, 0.0f);
    transform.y_axis() = Math::vec4(up, 0.0f);
    transform.z_axis() = Math::vec4(back, 0.0f);
    transform.position() = Math::vec4(x, y, z, 1.0f);
    Audio::AudioDevice::Instance()->SetListenerTransform(transform);
}

//------------------------------------------------------------------------------
/**
*/
void
Audio_SetGlobalVolume(float volume)
{
    if (Ready())
    {
        Audio::AudioDevice::Instance()->SetGlobalVolume(volume);
    }
}

} // namespace ScriptApi
} // namespace AudioFeature
