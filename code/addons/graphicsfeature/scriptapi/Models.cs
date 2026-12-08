//------------------------------------------------------------------------------
//  Models.cs
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
using System.Runtime.InteropServices;
using Nebula.Game;

namespace GraphicsFeature
{
    /// <summary>Entity models: showing and hiding them (Model is the component).</summary>
    public static class Models
    {
        /// <summary>
        /// Shows or hides the entity's model in every view, shadows included. False while the model is still
        /// loading, which sets its stages again: call it again once it's in.
        /// </summary>
        public static bool SetVisible(Entity entity, bool visible) => Native.SetVisible(entity.Id, visible);

        private static class Native
        {
            [DllImport("__Internal", EntryPoint = "Model_SetVisible")]
            [return: MarshalAs(UnmanagedType.U1)]
            public static extern bool SetVisible(ulong entity, [MarshalAs(UnmanagedType.U1)] bool visible);
        }
    }
}
