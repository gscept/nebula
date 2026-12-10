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
    }
}
