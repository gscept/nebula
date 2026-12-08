//------------------------------------------------------------------------------
//  cursorapi.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "render/stdneb.h"
#include "cursorapi.h"
#include "coregraphics/window.h"

namespace GraphicsFeature
{
namespace ScriptApi
{

//------------------------------------------------------------------------------
/**
*/
bool
Cursor_SetImage(const char* path, int hotX, int hotY)
{
    if (CoreGraphics::MainWindow == CoreGraphics::InvalidWindowId)
    {
        return false;
    }
    return CoreGraphics::WindowSetCursorImage(CoreGraphics::MainWindow, path != nullptr ? path : "", hotX, hotY);
}

} // namespace ScriptApi
} // namespace GraphicsFeature
