using System;
using System.Runtime.InteropServices;
using Api = Nebula.Game.NebulaApiV1;

namespace Nebula
{
    namespace Game
    {
        /// <summary>
        /// Instantiating prefabs at runtime. A prefab file is saved like a level, so each call loads the file into
        /// the world again, with new entities, and places its roots.
        /// </summary>
        public static class Prefab
        {
            [DllImport("__Internal", EntryPoint = "PrefabInstantiate")]
            private static extern UInt64 InstantiateNative(uint worldId, string path, Vector3 position, Quaternion orientation);

            /// <summary>
            /// Instantiate a prefab file ("proj:work/prefabs/units/Footsoldier.json") into the default world. The
            /// prefab's roots are moved so that its origin lands on position, turned by orientation. Children
            /// follow their parents. The script properties the file holds are created and given their values.
            /// </summary>
            /// <returns>The prefab's first root entity, or null when the file can't be read.</returns>
            public static Entity Instantiate(string path, Vector3 position, Quaternion orientation)
            {
                return Instantiate(World.Get(World.DEFAULT_WORLD), path, position, orientation);
            }

            /// <summary>
            /// Instantiate a prefab file into a world, see the other overload.
            /// </summary>
            public static Entity Instantiate(World world, string path, Vector3 position, Quaternion orientation)
            {
                UInt64 id = InstantiateNative(world.Id, path, position, orientation);
                if (!Api.IsValid(id))
                {
                    return null;
                }
                // The native entity is mirrored at the start of the next frame; the caller gets it now
                return world.GetEntity(id) ?? world.RegisterEntityFromNative(id);
            }
        }
    }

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
