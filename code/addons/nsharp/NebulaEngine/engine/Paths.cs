using System;
using System.Runtime.InteropServices;

namespace Nebula
{
    /// <summary>
    /// Engine paths for scripts.
    /// </summary>
    public static class Paths
    {
        [DllImport("__Internal", EntryPoint = "IoResolvePath")]
        private static extern int ResolveNative(string uri, byte[] buffer, int bufferSize);

        /// <summary>
        /// The local file system path of an engine path with assigns, such as "proj:work/data/tables/game.json".
        /// </summary>
        public static string Resolve(string uri)
        {
            byte[] buffer = new byte[512];
            int length = ResolveNative(uri, buffer, buffer.Length);
            if (length >= buffer.Length)
            {
                buffer = new byte[length + 1];
                length = ResolveNative(uri, buffer, buffer.Length);
            }
            return System.Text.Encoding.UTF8.GetString(buffer, 0, length);
        }
    }
}
