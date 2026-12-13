#pragma once
//------------------------------------------------------------------------------
/**
    GraphicsFeature::ScriptApi

    The script facing side of an entity's Model: showing and hiding it, material variants, joint transforms.

    Compiled as an object library the app puts into its executable, like the animation api.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "core/types.h"
#include "nsharp/nsconfig.h"

namespace GraphicsFeature
{
namespace ScriptApi
{

/// show or hide the entity's model in every view, shadows included. Returns false while the model is still
/// loading: loading sets its stages again, so call it again once it's in
NEBULA_EXPORT bool Model_SetVisible(uint64_t entity, bool visible);
/// draw every node of the entity's model with the variant of its own material whose resource has the suffix before
/// its extension ("_team0"), where that variant exists; an empty suffix goes back to the model's own materials.
/// Returns how many nodes draw the asked for material, or -1 while the model is still loading
NEBULA_EXPORT int Model_SetMaterialVariant(uint64_t entity, const char* suffix);
/// the animated transform of a joint of the entity's character in model space, relative to the entity, as the
/// last animation update left it. Writes 16 floats, column major, to out.
/// Returns false without a character, while its skeleton is still loading, or when it has no joint of that name
NEBULA_EXPORT bool Model_GetJointTransform(uint64_t entity, const char* joint, float* out);

} // namespace ScriptApi
} // namespace GraphicsFeature
