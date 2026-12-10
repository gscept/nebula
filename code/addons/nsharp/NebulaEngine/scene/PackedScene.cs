using System;
using Api = Nebula.Game.NebulaApiV1;

namespace Nebula
{
    namespace Game
    {
        /// <summary>
        /// A compiled scene, loaded once, that can be instantiated into its world many times.
        ///
        /// The loaded scene is reference counted on the native side: this object owns one reference,
        /// and the scene's data stays while any reference is held. It goes when this object is
        /// disposed or collected, with nothing to unload by hand.
        /// </summary>
        /// <remark>
        /// One object models one reference. Keeping the object in a field and instantiating from it
        /// repeatedly is the normal use: the file is read once, no matter how often it spawns.
        /// </remark>
        public sealed class PackedScene : IDisposable
        {
            private readonly World world;
            private UInt64 handle; // the native scene, 0 once released

            internal PackedScene(World world, UInt64 handle)
            {
                this.world = world;
                this.handle = handle;
            }

            /// <summary>
            /// Instantiate the scene into its world, with the scene's roots moved so that the file's
            /// origin lands on position, turned by orientation. Children follow their parents. The
            /// script properties the scene holds are created and given their values.
            /// </summary>
            /// <returns>The scene's first root entity, or null when the scene is released or its world is gone.</returns>
            public Entity Instantiate(Vector3 position, Quaternion orientation)
            {
                if (this.handle == 0)
                {
                    return null;
                }

                UInt64 id = Api.PackedSceneInstantiate(this.handle, position, orientation);
                if (!Api.IsValid(id))
                {
                    return null;
                }
                // The native entity is mirrored at the start of the next frame; the caller gets it now
                return this.world.GetEntity(id) ?? this.world.RegisterEntityFromNative(id);
            }

            /// <summary>
            /// Give up this object's reference to the loaded scene. While other references are held,
            /// the scene's data stays; when the last one goes, the scene is freed and drops out of
            /// the world's lookup by itself, so preloading its file again reads it fresh.
            /// </summary>
            public void Dispose()
            {
                if (this.handle != 0)
                {
                    UInt64 handle = this.handle;
                    this.handle = 0;
                    GC.SuppressFinalize(this);
                    Api.PackedSceneRelease(handle);
                }
            }

            ~PackedScene()
            {
                this.Dispose();
            }
        }
    }
}
