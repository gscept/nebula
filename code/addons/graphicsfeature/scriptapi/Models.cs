//------------------------------------------------------------------------------
//  Models.cs
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
using System.Runtime.InteropServices;
using Nebula.Game;

namespace GraphicsFeature
{
    /// <summary>Entity models: showing and hiding them, material variants (Model is the component).</summary>
    public static class Models
    {
        /// <summary>
        /// Shows or hides the entity's model in every view, shadows included. False while the model is still
        /// loading, which sets its stages again: call it again once it's in.
        /// </summary>
        public static bool SetVisible(Entity entity, bool visible) => Native.SetVisible(entity.Id, visible);

        /// <summary>
        /// Draws every node of the entity's model with the variant of its own material whose resource has the
        /// suffix before its extension, like "_team0" for mat:Units/Unit_Archer_team0.mat. Nodes whose material has
        /// no such variant keep theirs; an empty suffix goes back to the model's own materials. Returns how many
        /// nodes draw the variant (or their own material, for ""), or -1 while the model is still loading: call
        /// it again once it's in.
        /// </summary>
        public static int SetMaterialVariant(Entity entity, string suffix) => Native.SetMaterialVariant(entity.Id, suffix ?? "");

        private static class Native
        {
            [DllImport("__Internal", EntryPoint = "Model_SetMaterialVariant")]
            public static extern int SetMaterialVariant(ulong entity, [MarshalAs(UnmanagedType.LPUTF8Str)] string suffix);

            [DllImport("__Internal", EntryPoint = "Model_SetVisible")]
            [return: MarshalAs(UnmanagedType.U1)]
            public static extern bool SetVisible(ulong entity, [MarshalAs(UnmanagedType.U1)] bool visible);
        }
    }
}
