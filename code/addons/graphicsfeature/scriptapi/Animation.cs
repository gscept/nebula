//------------------------------------------------------------------------------
//  Animation.cs
//  The managed side of character animation: playing the clips of an entity's Model, and the clip events it
//  fired.
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
using System;
using System.Runtime.InteropServices;
using System.Text;
using Nebula.Game;

namespace GraphicsFeature
{
    /// <summary>How a clip joins the clips on its track, Characters::EnqueueMode.</summary>
    public enum EnqueueMode
    {
        /// <summary>Play after the clips queued on the track.</summary>
        Append = 0,
        /// <summary>Replace what plays on the track.</summary>
        Replace = 1,
        /// <summary>Do nothing if the same clip already plays.</summary>
        IgnoreIfSame = 2,
    }

    /// <summary>
    /// Plays the clips of an entity's character model. A model is a character once its skeleton and animation are
    /// loaded, which can take a few frames after the entity is created.
    /// </summary>
    public static class Animation
    {
        private static byte[] eventBuffer = new byte[256];

        /// <summary>
        /// Play a clip on a track. A loop count of 0 loops it until something else plays on the track; fades are in
        /// seconds. False if the model has no such clip or isn't a character yet.
        /// </summary>
        public static bool Play(Entity entity, string clip, int track = 0, EnqueueMode mode = EnqueueMode.Replace,
            int loopCount = 1, float fadeIn = 0.2f, float fadeOut = 0.2f, float timeFactor = 1.0f)
        {
            return Native.PlayClip(entity.Id, clip, track, (int)mode, loopCount, fadeIn, fadeOut, timeFactor);
        }

        /// <summary>Stop the clips on a track.</summary>
        public static void Stop(Entity entity, int track = 0, float fadeOut = 0.0f) => Native.StopTrack(entity.Id, track, fadeOut);

        /// <summary>A clip's length in seconds, -1 if the model has no such clip.</summary>
        public static float GetClipDuration(Entity entity, string clip) => Native.GetClipDuration(entity.Id, clip);

        /// <summary>Whether the entity's model is a character whose clips can be played yet.</summary>
        public static bool IsCharacter(Entity entity) => Native.IsCharacter(entity.Id);

        /// <summary>
        /// The names of the clip events the character fired in the last animation update. Read them every frame,
        /// they're replaced with the next update.
        /// </summary>
        public static string[] GetFiredEvents(Entity entity)
        {
            int length = Native.GetFiredEvents(entity.Id, eventBuffer, eventBuffer.Length);
            if (length == 0)
            {
                return Array.Empty<string>();
            }
            if (length >= eventBuffer.Length)
            {
                eventBuffer = new byte[length + 1];
                length = Native.GetFiredEvents(entity.Id, eventBuffer, eventBuffer.Length);
            }
            return Encoding.UTF8.GetString(eventBuffer, 0, length).Split('\n');
        }

        private static class Native
        {
            [DllImport("__Internal", EntryPoint = "Anim_PlayClip")]
            [return: MarshalAs(UnmanagedType.I1)]
            public static extern bool PlayClip(ulong entity, [MarshalAs(UnmanagedType.LPUTF8Str)] string clip, int track,
                int mode, int loopCount, float fadeIn, float fadeOut, float timeFactor);

            [DllImport("__Internal", EntryPoint = "Anim_StopTrack")]
            public static extern void StopTrack(ulong entity, int track, float fadeOut);

            [DllImport("__Internal", EntryPoint = "Anim_GetClipDuration")]
            public static extern float GetClipDuration(ulong entity, [MarshalAs(UnmanagedType.LPUTF8Str)] string clip);

            [DllImport("__Internal", EntryPoint = "Anim_IsCharacter")]
            [return: MarshalAs(UnmanagedType.I1)]
            public static extern bool IsCharacter(ulong entity);

            [DllImport("__Internal", EntryPoint = "Anim_GetFiredEvents")]
            public static extern int GetFiredEvents(ulong entity, byte[] buffer, int bufferSize);
        }
    }
}
