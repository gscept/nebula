//------------------------------------------------------------------------------
//  Audio.cs
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
using System.Runtime.InteropServices;
using Nebula;

namespace AudioFeature
{
    /// <summary>
    /// The audio device: clips (wav, ogg, mp3, flac, by path; assigns like proj: resolve), played flat or at a point
    /// in the world, and the listener. Clips and playing instances are ids; an instance that has finished just
    /// isn't playing anymore.
    /// </summary>
    public static class Audio
    {
        public const uint InvalidClip = 0xFFFFFFFF;

        /// <summary>
        /// Loads a clip once, later calls return the same id. InvalidClip if it doesn't load. A streamed clip stays on
        /// disk and is decoded while it plays, for music; the others are decoded into memory here.
        /// </summary>
        public static uint LoadClip(string path, bool stream = false) => Native.LoadClip(path, stream);

        /// <summary>Plays a clip without position (music, UI); pan from -1 (left) to 1 (right).</summary>
        public static uint Play(uint clip, float volume = 1.0f, float pan = 0.0f, bool loop = false) => Native.Play(clip, volume, pan, loop);

        /// <summary>Plays a clip at a point: full volume up to minDistance, fading linearly to silence at maxDistance.</summary>
        public static uint PlayAt(uint clip, Vector3 position, float volume = 1.0f, float minDistance = 1.0f, float maxDistance = 100.0f, bool loop = false)
            => Native.PlaySpatial(clip, volume, position.X, position.Y, position.Z, minDistance, maxDistance, loop);

        public static void Stop(uint instance) => Native.Stop(instance);

        public static bool IsPlaying(uint instance) => Native.IsPlaying(instance);

        public static void SetPosition(uint instance, Vector3 position) => Native.SetPosition(instance, position.X, position.Y, position.Z);

        public static void SetVolume(uint instance, float volume) => Native.SetVolume(instance, volume);

        /// <summary>The speed an instance plays at and with it its pitch: 1 is as recorded, 2 an octave up. Has to be above 0.</summary>
        public static void SetPitch(uint instance, float pitch) => Native.SetPitch(instance, pitch);

        /// <summary>Places the listener, usually at the camera: where it is, the way it faces, its up.</summary>
        public static void SetListener(Vector3 position, Vector3 forward, Vector3 up)
            => Native.SetListener(position.X, position.Y, position.Z, forward.X, forward.Y, forward.Z, up.X, up.Y, up.Z);

        /// <summary>The volume everything is mixed at.</summary>
        public static void SetGlobalVolume(float volume) => Native.SetGlobalVolume(volume);

        private static class Native
        {
            [DllImport("__Internal", EntryPoint = "Audio_LoadClip")]
            public static extern uint LoadClip([MarshalAs(UnmanagedType.LPUTF8Str)] string path, [MarshalAs(UnmanagedType.U1)] bool stream);

            [DllImport("__Internal", EntryPoint = "Audio_Play")]
            public static extern uint Play(uint clip, float volume, float pan, [MarshalAs(UnmanagedType.U1)] bool loop);

            [DllImport("__Internal", EntryPoint = "Audio_PlaySpatial")]
            public static extern uint PlaySpatial(uint clip, float volume, float x, float y, float z, float minDistance, float maxDistance, [MarshalAs(UnmanagedType.U1)] bool loop);

            [DllImport("__Internal", EntryPoint = "Audio_Stop")]
            public static extern void Stop(uint instance);

            [DllImport("__Internal", EntryPoint = "Audio_IsPlaying")]
            [return: MarshalAs(UnmanagedType.U1)]
            public static extern bool IsPlaying(uint instance);

            [DllImport("__Internal", EntryPoint = "Audio_SetPosition")]
            public static extern void SetPosition(uint instance, float x, float y, float z);

            [DllImport("__Internal", EntryPoint = "Audio_SetVolume")]
            public static extern void SetVolume(uint instance, float volume);

            [DllImport("__Internal", EntryPoint = "Audio_SetPitch")]
            public static extern void SetPitch(uint instance, float pitch);

            [DllImport("__Internal", EntryPoint = "Audio_SetListener")]
            public static extern void SetListener(float x, float y, float z, float fx, float fy, float fz, float ux, float uy, float uz);

            [DllImport("__Internal", EntryPoint = "Audio_SetGlobalVolume")]
            public static extern void SetGlobalVolume(float volume);
        }
    }
}
