//------------------------------------------------------------------------------
//  Window.cs
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
using System.Runtime.InteropServices;

namespace GraphicsFeature
{
    /// <summary>The main window: its size and fullscreen mode, for a game's display options.</summary>
    public static class Window
    {
        /// <summary>The window's size in pixels, (0, 0) before there is a window.</summary>
        public static (int Width, int Height) Size
        {
            get
            {
                return Native.GetSize(out int width, out int height) ? (width, height) : (0, 0);
            }
        }

        /// <summary>Width over height, 16:9 before there is a window.</summary>
        public static float AspectRatio
        {
            get
            {
                (int width, int height) = Size;
                return height > 0 ? (float)width / height : 16.0f / 9.0f;
            }
        }

        /// <summary>Resize the window, in a window or in fullscreen.</summary>
        public static void Resize(int width, int height) => Native.Resize(width, height);

        /// <summary>Fullscreen on the primary monitor, at its resolution, or back to a window.</summary>
        public static bool Fullscreen
        {
            get => Native.IsFullscreen();
            set => Native.SetFullscreen(value);
        }

        /// <summary>Write the frame the window last showed, panels included, to a PNG file.</summary>
        public static void Screenshot(string path) => Native.Screenshot(path);

        private static class Native
        {
            [DllImport("__Internal", EntryPoint = "Window_GetSize")]
            [return: MarshalAs(UnmanagedType.U1)]
            public static extern bool GetSize(out int width, out int height);

            [DllImport("__Internal", EntryPoint = "Window_Resize")]
            public static extern void Resize(int width, int height);

            [DllImport("__Internal", EntryPoint = "Window_SetFullscreen")]
            public static extern void SetFullscreen([MarshalAs(UnmanagedType.U1)] bool fullscreen);

            [DllImport("__Internal", EntryPoint = "Window_IsFullscreen")]
            [return: MarshalAs(UnmanagedType.U1)]
            public static extern bool IsFullscreen();

            [DllImport("__Internal", EntryPoint = "Window_Screenshot")]
            public static extern void Screenshot([MarshalAs(UnmanagedType.LPUTF8Str)] string path);
        }
    }
}
