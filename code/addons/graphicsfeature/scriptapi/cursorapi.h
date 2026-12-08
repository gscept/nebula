#pragma once
//------------------------------------------------------------------------------
/**
    GraphicsFeature::ScriptApi, the cursor

    The main window's mouse cursor for scripts: an image in place of the system arrow.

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

/// show an image (png, tga...) as the main window's cursor, the hot spot in pixels from its top left. An empty
/// or null path brings the system arrow back. False if there is no window or the image doesn't load
NEBULA_EXPORT bool Cursor_SetImage(const char* path, int hotX, int hotY);

} // namespace ScriptApi
} // namespace GraphicsFeature
