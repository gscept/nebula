//------------------------------------------------------------------------------
//  Cursor.cs
//  The main window's mouse cursor.
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
using System.Runtime.InteropServices;

namespace GraphicsFeature
{
    /// <summary>The main window's mouse cursor: an image in place of the system arrow.</summary>
    public static class Cursor
    {
        /// <summary>
        /// Show an image (png, tga...) as the cursor at its own size, the hot spot in pixels from its top left.
        /// False if there is no window yet or the image doesn't load.
        /// </summary>
        public static bool SetImage(string path, int hotX, int hotY) => Native.SetImage(path, hotX, hotY);

        /// <summary>Bring the system arrow back.</summary>
        public static void Reset() => Native.SetImage(null, 0, 0);

        private static class Native
        {
            [DllImport("__Internal", EntryPoint = "Cursor_SetImage")]
            [return: MarshalAs(UnmanagedType.U1)]
            public static extern bool SetImage([MarshalAs(UnmanagedType.LPUTF8Str)] string path, int hotX, int hotY);
        }
    }
}
