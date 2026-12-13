#pragma once
//------------------------------------------------------------------------------
/**
    GraphicsFeature::ScriptApi, the main window

    The main window's size and fullscreen mode for scripts, for a game's display options.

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

/// the main window's size in pixels, false if there is no window
NEBULA_EXPORT bool Window_GetSize(int* width, int* height);
/// resize the main window, in a window or in fullscreen
NEBULA_EXPORT void Window_Resize(int width, int height);
/// go to or leave fullscreen on the primary monitor
NEBULA_EXPORT void Window_SetFullscreen(bool fullscreen);
///
NEBULA_EXPORT bool Window_IsFullscreen();
/// write the frame the window last showed to a PNG file at the given local path
NEBULA_EXPORT void Window_Screenshot(const char* path);

} // namespace ScriptApi
} // namespace GraphicsFeature
