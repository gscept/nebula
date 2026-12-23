//------------------------------------------------------------------------------
//  audiodevice.cc
//  (C) 2019-2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "audiodevice.h"
#include "soloud.h"
#include "soloud_wav.h"
#include "soloud_wavstream.h"

#include "io/uri.h"

namespace Audio
{

__ImplementClass(Audio::AudioDevice, 'AIOD', Core::RefCounted) __ImplementSingleton(Audio::AudioDevice)

    static SoLoud::Soloud* soloud;

//------------------------------------------------------------------------------
/**
*/
AudioDevice::AudioDevice() {__ConstructSingleton}

//------------------------------------------------------------------------------
/**
*/
AudioDevice::~AudioDevice()
{
    __DestructSingleton
}

//------------------------------------------------------------------------------
/**
*/
bool
AudioDevice::Open()
{
    soloud = new SoLoud::Soloud;
    auto result = soloud->init(SoLoud::Soloud::CLIP_ROUNDOFF);
    if (result != SoLoud::SO_NO_ERROR)
    {
        n_warning("Could not initialize SoLoud audio backend: %s\n", soloud->getErrorString(result));
        delete soloud;
        soloud = nullptr;
        return false;
    }
    soloud->setMaxActiveVoiceCount(32);
    this->ResetListener();

    _setup_grouped_timer(AudioOnFrameTime, "Audio Subsystem");
    _setup_grouped_counter(AudioNumberOfSoundsPlaying, "Audio Subsystem");

    return true;
}

//------------------------------------------------------------------------------
/**
*/
bool
AudioDevice::Close()
{
    soloud->deinit();
    delete soloud;

    _discard_timer(AudioOnFrameTime);
    _end_counter(AudioNumberOfSoundsPlaying);
    _discard_counter(AudioNumberOfSoundsPlaying);

    return true;
}

//------------------------------------------------------------------------------
/**
*/
void
AudioDevice::OnFrame()
{
    _start_timer(AudioOnFrameTime);

    soloud->update3dAudio();

    _stop_timer(AudioOnFrameTime);
    _begin_counter(AudioNumberOfSoundsPlaying);
    _set_counter(AudioNumberOfSoundsPlaying, soloud->getActiveVoiceCount());
    _end_counter(AudioNumberOfSoundsPlaying);
}

//------------------------------------------------------------------------------
/**
*/
ClipId
AudioDevice::FindOrLoadClip(Resources::ResourceName const& name, bool stream)
{
    if (!name.IsValid())
    {
        return ClipId::Invalid();
    }

    IndexT index = this->clipMap.FindIndex(name);
    if (index != InvalidIndex)
    {
        return this->clipMap.ValueAtIndex(index);
    }

    IO::URI uri(name.Value());
    const Util::String path = uri.LocalPath();
    SoLoud::AudioSource* source = nullptr;
    SoLoud::result result;
    if (stream)
    {
        SoLoud::WavStream* wav = new SoLoud::WavStream();
        result = wav->load(path.AsCharPtr());
        source = wav;
    }
    else
    {
        SoLoud::Wav* wav = new SoLoud::Wav();
        result = wav->load(path.AsCharPtr());
        source = wav;
    }
    if (result != SoLoud::SOLOUD_ERRORS::SO_NO_ERROR)
    {
        delete source;
        return ClipId::Invalid();
    }
    source->set3dAttenuation(SoLoud::AudioSource::ATTENUATION_MODELS::LINEAR_DISTANCE, 1.0f);

    ClipId clip = this->wavs.Alloc();
    this->wavs.Get<WavAllocator::WAV>(clip.id) = source;
    this->wavs.Get<WavAllocator::REFCOUNT>(clip.id) = 0;
    this->clipMap.Add(name, clip);
    return clip;
}

//------------------------------------------------------------------------------
/**
*/
ClipId
AudioDevice::LoadClip(Resources::ResourceName const& name, bool stream)
{
    const ClipId clip = this->FindOrLoadClip(name, stream);
    if (clip != ClipId::Invalid())
    {
        this->wavs.Get<WavAllocator::REFCOUNT>(clip.id)++;
    }
    return clip;
}

//------------------------------------------------------------------------------
/**
    A clip nothing uses anymore: stopped, freed, and forgotten by name
*/
void
AudioDevice::FreeClip(ClipId const clip)
{
    SoLoud::AudioSource*& wav = this->wavs.Get<WavAllocator::WAV>(clip.id);
    if (wav != nullptr)
    {
        soloud->stopAudioSource(*wav);
        delete wav;
        wav = nullptr;
    }
    for (IndexT i = 0; i < this->clipMap.Size(); i++)
    {
        if (this->clipMap.ValueAtIndex(i) == clip)
        {
            this->clipMap.EraseAtIndex(i);
            break;
        }
    }
    this->wavs.Dealloc(clip.id);
}

//------------------------------------------------------------------------------
/**
*/
void
AudioDevice::UnloadClip(ClipId const clip)
{
    if (clip == InvalidClipId)
        return;

    uint& refCount = this->wavs.Get<WavAllocator::REFCOUNT>(clip.id);
    refCount--;
    if (refCount == 0)
    {
        this->FreeClip(clip);
    }
}

//------------------------------------------------------------------------------
/**
*/
AudioEmitterId
AudioDevice::CreateAudioEmitter(Resources::ResourceName const& name)
{
    const ClipId clip = this->FindOrLoadClip(name, false);
    if (clip == ClipId::Invalid())
    {
        return AudioEmitterId::Invalid();
    }

    AudioEmitterId aeid = this->emitterAllocator.Alloc();
    this->wavs.Get<WavAllocator::REFCOUNT>(clip.id)++;
    this->emitterAllocator.Get<EmitterSlot::CLIPID>(aeid.id) = clip;
    this->emitterAllocator.Get<EmitterSlot::VOLUME>(aeid.id) = 1.0f;
    this->emitterAllocator.Get<EmitterSlot::MINDISTANCE>(aeid.id) = 1.0f;
    this->emitterAllocator.Get<EmitterSlot::MAXDISTANCE>(aeid.id) = 1000000.0f;
    this->emitterAllocator.Get<EmitterSlot::PAN>(aeid.id) = 0.0f;
    this->emitterAllocator.Get<EmitterSlot::SPATIALIZE>(aeid.id) = true;
    this->emitterAllocator.Get<EmitterSlot::CLOCK>(aeid.id) = 0.0f;

    return aeid;
}

//------------------------------------------------------------------------------
/**
*/
void
AudioDevice::DestroyAudioEmitter(AudioEmitterId const id)
{
    ClipId clip = this->emitterAllocator.Get<EmitterSlot::CLIPID>(id.id);
    uint& refCount = this->wavs.Get<WavAllocator::REFCOUNT>(clip.id);
    refCount--;
    if (refCount == 0)
    {
        this->FreeClip(clip);
    }

    this->emitterAllocator.Dealloc(id.id);
}

//------------------------------------------------------------------------------
/**
*/
ClipInstanceId
AudioDevice::Play(ClipId clip, float volume, float pan, bool loop, float clock)
{
    ClipInstanceId instance;
    SoLoud::AudioSource& wav = *this->wavs.Get<WavAllocator::WAV>(clip.id);

    if (clock == 0.0f)
    {
        instance.id = soloud->play(wav, volume, pan);
    }
    else
    {
        instance.id = soloud->playClocked(clock, wav, volume, pan);
    }

    soloud->setLooping(instance.id, loop);
    return instance;
}

//------------------------------------------------------------------------------
/**
*/
ClipInstanceId
AudioDevice::PlaySpatial(
    ClipId clip,
    float volume,
    Math::vec3 const& pos,
    Math::vec3 const& vel,
    float minDistance,
    float maxDistance,
    bool loop,
    float clock
)
{
    ClipInstanceId instance;
    SoLoud::AudioSource& wav = *this->wavs.Get<WavAllocator::WAV>(clip.id);

    if (clock > 0)
    {
        instance.id = soloud->play3dClocked(clock, wav, pos.x, pos.y, pos.z, vel.x, vel.y, vel.z, volume);
    }
    else
    {
        instance.id = soloud->play3d(wav, pos.x, pos.y, pos.z, vel.x, vel.y, vel.z, volume);
    }
    soloud->set3dSourceMinMaxDistance(instance.id, minDistance, maxDistance);
    soloud->setLooping(instance.id, loop);
    // TODO: Attenuation model!
    return instance;
}

//------------------------------------------------------------------------------
/**
*/
ClipInstanceId
AudioDevice::Play(AudioEmitterId id, bool loop)
{
    auto& clip = this->emitterAllocator.Get<EmitterSlot::CLIPID>(id.id);
    auto& vol = this->emitterAllocator.Get<EmitterSlot::VOLUME>(id.id);
    auto& spatialize = this->emitterAllocator.Get<EmitterSlot::SPATIALIZE>(id.id);
    auto& clock = this->emitterAllocator.Get<EmitterSlot::CLOCK>(id.id);
    SoLoud::AudioSource& wav = *this->wavs.Get<WavAllocator::WAV>(clip.id);

    ClipInstanceId instance;
    if (spatialize)
    {
        auto& pos = this->emitterAllocator.Get<EmitterSlot::POSITION>(id.id);
        auto& vel = this->emitterAllocator.Get<EmitterSlot::VELOCITY>(id.id);
        auto& min = this->emitterAllocator.Get<EmitterSlot::MINDISTANCE>(id.id);
        auto& max = this->emitterAllocator.Get<EmitterSlot::MAXDISTANCE>(id.id);

        if (clock > 0)
        {
            instance.id = soloud->play3dClocked(clock, wav, pos.x, pos.y, pos.z, vel.x, vel.y, vel.z, vol);
        }
        else
        {
            instance.id = soloud->play3d(wav, pos.x, pos.y, pos.z, vel.x, vel.y, vel.z, vol);
        }
        soloud->set3dSourceMinMaxDistance(instance.id, min, max);
    }
    else
    {
        auto& pan = this->emitterAllocator.Get<EmitterSlot::PAN>(id.id);
        if (clock == 0.0f)
        {
            instance.id = soloud->play(wav, vol, pan);
        }
        else
        {
            instance.id = soloud->playClocked(clock, wav, vol, pan);
        }
    }

    soloud->setLooping(instance.id, loop);
    return instance;
}

//------------------------------------------------------------------------------
/**
*/
void
AudioDevice::StopInstance(ClipInstanceId id)
{
    soloud->stop(id.id);
}

//------------------------------------------------------------------------------
/**
*/
void
AudioDevice::Stop(ClipId id)
{
    soloud->stopAudioSource(*this->wavs.Get<WavAllocator::WAV>(id.id));
}

//------------------------------------------------------------------------------
/**
*/
void
AudioDevice::SetSpatialize(AudioEmitterId id, bool value)
{
    this->emitterAllocator.Get<EmitterSlot::SPATIALIZE>(id.id) = value;
}

//------------------------------------------------------------------------------
/**
*/
void
AudioDevice::SetPosition(AudioEmitterId id, Math::point const& pos)
{
    this->emitterAllocator.Get<EmitterSlot::POSITION>(id.id) = pos;
}

//------------------------------------------------------------------------------
/**
*/
void
AudioDevice::SetVelocity(AudioEmitterId id, Math::vector const& vel)
{
    this->emitterAllocator.Get<EmitterSlot::VELOCITY>(id.id) = vel;
}

//------------------------------------------------------------------------------
/**
*/
void
AudioDevice::SetMaxDistance(AudioEmitterId id, float value)
{
    this->emitterAllocator.Get<EmitterSlot::MAXDISTANCE>(id.id) = value;
}

//------------------------------------------------------------------------------
/**
*/
void
AudioDevice::SetMinDistance(AudioEmitterId id, float value)
{
    this->emitterAllocator.Get<EmitterSlot::MINDISTANCE>(id.id) = value;
}

//------------------------------------------------------------------------------
/**
*/
void
AudioDevice::SetClock(AudioEmitterId id, float value)
{
    this->emitterAllocator.Get<EmitterSlot::CLOCK>(id.id) = value;
}

//------------------------------------------------------------------------------
/**
*/
void
AudioDevice::SetPan(AudioEmitterId id, float value)
{
    this->emitterAllocator.Get<EmitterSlot::PAN>(id.id) = value;
}

//------------------------------------------------------------------------------
/**
*/
void
AudioDevice::UpdatePosition(ClipInstanceId id, Math::point const& pos)
{
    soloud->set3dSourcePosition(id.id, pos.x, pos.y, pos.z);
}

//------------------------------------------------------------------------------
/**
*/
void
AudioDevice::SetVolume(ClipInstanceId id, float volume)
{
    soloud->setVolume(id.id, volume);
}

//------------------------------------------------------------------------------
/**
*/
void
AudioDevice::SetPitch(ClipInstanceId id, float pitch)
{
    soloud->setRelativePlaySpeed(id.id, pitch);
}

//------------------------------------------------------------------------------
/**
*/
void
AudioDevice::SetAttenuation(ClipInstanceId id, uint model, float rolloff)
{
    soloud->set3dSourceAttenuation(id.id, model, rolloff);
}

//------------------------------------------------------------------------------
/**
*/
void
AudioDevice::SetGlobalVolume(float volume)
{
    soloud->setGlobalVolume(volume);
}

//------------------------------------------------------------------------------
/**
*/
void
AudioDevice::UpdateVelocity(ClipInstanceId id, Math::vector const& vel)
{
    soloud->set3dSourceVelocity(id.id, vel.x, vel.y, vel.z);
}

//------------------------------------------------------------------------------
/**
*/
void
AudioDevice::SetListenerTransform(Math::mat4 const& transform)
{
    auto& pos = transform.position();
    auto& fw = transform.z_axis();
    auto& up = transform.y_axis();
    this->listener.position[0] = pos.x;
    this->listener.position[1] = pos.y;
    this->listener.position[2] = pos.z;
    this->listener.forward[0] = -fw.x;
    this->listener.forward[1] = -fw.y;
    this->listener.forward[2] = -fw.z;
    this->listener.up[0] = up.x;
    this->listener.up[1] = up.y;
    this->listener.up[2] = up.z;

    soloud->set3dListenerParameters(
        this->listener.position[0],
        this->listener.position[1],
        this->listener.position[2],
        this->listener.forward[0],
        this->listener.forward[1],
        this->listener.forward[2],
        this->listener.up[0],
        this->listener.up[1],
        this->listener.up[2],
        this->listener.velocity[0],
        this->listener.velocity[1],
        this->listener.velocity[2]
    );
}

//------------------------------------------------------------------------------
/**
*/
void
AudioDevice::SetListenerVelocity(Math::vector const& vel)
{
    this->listener.velocity[0] = vel.x;
    this->listener.velocity[0] = vel.y;
    this->listener.velocity[0] = vel.z;
    soloud->set3dListenerVelocity(vel.x, vel.y, vel.z);
}

//------------------------------------------------------------------------------
/**
*/
void
AudioDevice::SetSpeedOfSound(float value)
{
    soloud->set3dSoundSpeed(value);
}

//------------------------------------------------------------------------------
/**
*/
void
AudioDevice::ResetListener()
{
    this->listener = Listener();
}

//------------------------------------------------------------------------------
/**
*/
bool
AudioDevice::IsValid(ClipInstanceId id)
{
    return soloud->isValidVoiceHandle(id.id);
}

} // namespace Audio
