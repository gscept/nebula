//------------------------------------------------------------------------------
//  windowapi.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "render/stdneb.h"
#include "windowapi.h"
#include "coregraphics/window.h"

namespace GraphicsFeature
{
namespace ScriptApi
{

//------------------------------------------------------------------------------
/**
*/
bool
Window_GetSize(int* width, int* height)
{
    if (CoreGraphics::MainWindow == CoreGraphics::InvalidWindowId)
    {
        return false;
    }
    const CoreGraphics::DisplayMode mode = CoreGraphics::WindowGetDisplayMode(CoreGraphics::MainWindow);
    *width = mode.GetWidth();
    *height = mode.GetHeight();
    return true;
}

//------------------------------------------------------------------------------
/**
*/
void
Window_Resize(int width, int height)
{
    if (CoreGraphics::MainWindow == CoreGraphics::InvalidWindowId || width <= 0 || height <= 0)
    {
        return;
    }
    CoreGraphics::WindowResize(CoreGraphics::MainWindow, width, height);
}

//------------------------------------------------------------------------------
/**
*/
void
Window_SetFullscreen(bool fullscreen)
{
    if (CoreGraphics::MainWindow == CoreGraphics::InvalidWindowId)
    {
        return;
    }
    CoreGraphics::WindowApplyFullscreen(CoreGraphics::MainWindow, CoreGraphics::Adapter::Primary, fullscreen);
}

//------------------------------------------------------------------------------
/**
*/
bool
Window_IsFullscreen()
{
    if (CoreGraphics::MainWindow == CoreGraphics::InvalidWindowId)
    {
        return false;
    }
    return CoreGraphics::WindowIsFullscreen(CoreGraphics::MainWindow);
}

} // namespace ScriptApi
} // namespace GraphicsFeature
