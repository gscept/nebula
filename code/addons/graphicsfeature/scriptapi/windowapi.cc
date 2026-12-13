//------------------------------------------------------------------------------
//  windowapi.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "render/stdneb.h"
#include "windowapi.h"
#include "coregraphics/window.h"
#include "coregraphics/image.h"
#include "coregraphics/pixelformat.h"
#include "frame/default.h"
#include "io/uri.h"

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

//------------------------------------------------------------------------------
/**
*/
void
Window_Screenshot(const char* path)
{
    if (path == nullptr || path[0] == 0)
    {
        return;
    }
    if (CoreGraphics::MainWindow == CoreGraphics::InvalidWindowId)
    {
        return;
    }

    const CoreGraphics::TextureId color = FrameScript_default::Texture_ColorBuffer();
    if (color == CoreGraphics::InvalidTextureId)
    {
        return;
    }

    // the color buffer has already been put in transfer-read layout for the window's
    // present copy, so the readback asks for the layout it is already in
    const CoreGraphics::ImageId image = CoreGraphics::CreateImage(color, CoreGraphics::PipelineStage::TransferRead);

    CoreGraphics::ImageLoadInfo& loadInfo = CoreGraphics::imageAllocator.Get<0>(image.id);

    // the color buffer stores its bytes as B,G,R,A but the PNG channels are R,G,B,A, so
    // the red and blue bytes trade places before the file is written
    if (loadInfo.format == CoreGraphics::PixelFormat::SRGBA8 && loadInfo.data.stbiData8 != nullptr)
    {
        ubyte* pixels = loadInfo.data.stbiData8;
        const SizeT numPixels = (SizeT)loadInfo.width * (SizeT)loadInfo.height;
        for (SizeT i = 0; i < numPixels; i++)
        {
            const ubyte blue = pixels[i * 4];
            pixels[i * 4] = pixels[i * 4 + 2];
            pixels[i * 4 + 2] = blue;
        }
    }

    if (!CoreGraphics::ImageSaveToFile(image, CoreGraphics::ImageContainer::PNG, IO::URI(path)))
    {
        n_warning("Window_Screenshot: could not write '%s'\n", path);
    }
    CoreGraphics::DestroyImage(image);
}

} // namespace ScriptApi
} // namespace GraphicsFeature
