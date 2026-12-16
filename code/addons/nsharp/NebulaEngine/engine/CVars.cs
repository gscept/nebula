using System;
using System.Runtime.InteropServices;

namespace Nebula
{
    /// <summary>
    /// Console variables, such as r_debug.
    /// </summary>
    public static class CVars
    {
        [DllImport("__Internal", EntryPoint = "CVarSetInt")]
        [return: MarshalAs(UnmanagedType.U1)]
        private static extern bool SetIntNative([MarshalAs(UnmanagedType.LPUTF8Str)] string name, int value);

        /// <summary>Set an integer console variable. False if there is no such variable.</summary>
        public static bool SetInt(string name, int value) => SetIntNative(name, value);

        [DllImport("__Internal", EntryPoint = "CVarSetFloat")]
        [return: MarshalAs(UnmanagedType.U1)]
        private static extern bool SetFloatNative([MarshalAs(UnmanagedType.LPUTF8Str)] string name, float value);

        /// <summary>Set a float console variable. False if there is no such variable.</summary>
        public static bool SetFloat(string name, float value) => SetFloatNative(name, value);

        [DllImport("__Internal", EntryPoint = "CVarGetInt")]
        private static extern int GetIntNative([MarshalAs(UnmanagedType.LPUTF8Str)] string name, int defaultValue);

        /// <summary>Read an integer console variable. defaultValue if there is no such variable.</summary>
        public static int GetInt(string name, int defaultValue = 0) => GetIntNative(name, defaultValue);

        [DllImport("__Internal", EntryPoint = "CVarGetFloat")]
        private static extern float GetFloatNative([MarshalAs(UnmanagedType.LPUTF8Str)] string name, float defaultValue);

        /// <summary>Read a float console variable. defaultValue if there is no such variable.</summary>
        public static float GetFloat(string name, float defaultValue = 0) => GetFloatNative(name, defaultValue);

        [DllImport("__Internal", EntryPoint = "CVarGetString")]
        private static extern int GetStringNative([MarshalAs(UnmanagedType.LPUTF8Str)] string name, byte[] buffer, int bufferSize);

        /// <summary>Read a string console variable. empty string if there is no such variable.</summary>
        public static string GetString(string name)
        {
            byte[] buffer = new byte[256];
            int length = GetStringNative(name, buffer, buffer.Length);
            if (length >= buffer.Length)
            {
                buffer = new byte[length + 1];
                length = GetStringNative(name, buffer, buffer.Length);
            }
            return System.Text.Encoding.UTF8.GetString(buffer, 0, length);
        }
    }
}
