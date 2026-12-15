#pragma once
#ifndef DEBUG_DISPLAYPAGEHANDLER_H
#define DEBUG_DISPLAYPAGEHANDLER_H
//------------------------------------------------------------------------------
/**
    @class Debug::DisplayPageHandler

    Provide information about the display to the debug http server.

    The page shows a live screenshot of the main window, every swapchain
    backbuffer of every window, and the textures and buffers the graphics
    device currently holds. Images can be looked at as pictures, they are
    copied out of graphics memory on request.

    Endpoints:

    http://host/display                           overview page
    http://host/display/screenshot?fmt=[format]   screenshot of the main window
    http://host/display/framebuffer?window=w&image=i&fmt=[format]
    http://host/display/texture?view=id&mip=n&fmt=[format]

    Where format is one of png,jpg.

    @copyright
    (C) 2007 Radon Labs GmbH
    (C) 2013-2020 Individual contributors, see AUTHORS file
    (C) 2026 Individual contributors, see AUTHORS file
*/
#include "http/httprequesthandler.h"
#include "coregraphics/adapter.h"
#include "http/html/htmlpagewriter.h"

//------------------------------------------------------------------------------
namespace Debug
{
class DisplayPageHandler : public Http::HttpRequestHandler
{
    __DeclareClass(DisplayPageHandler);
public:
    /// constructor
    DisplayPageHandler();
    /// handle a http request, the handler is expected to fill the content stream with response data
    virtual void HandleRequest(const Ptr<Http::HttpRequest>& request);

private:
    /// write info about an adapter
    void WriteAdapterInfo(CoreGraphics::Adapter::Code adapter, const Ptr<Http::HtmlPageWriter>& htmlWriter);
    /// write a window's properties and its swapchain backbuffers, with links to view each one
    void WriteWindow(const CoreGraphics::WindowId window, const IndexT windowIndex, const Ptr<Http::HtmlPageWriter>& htmlWriter);
    /// write the list of textures the graphics device holds
    void WriteTextures(const Ptr<Http::HtmlPageWriter>& htmlWriter);
    /// write the list of buffers the graphics device holds
    void WriteBuffers(const Ptr<Http::HtmlPageWriter>& htmlWriter);
    /// write a screenshot
    Http::HttpStatus::Code WriteScreenshot(const Util::String& fileFormat, const Ptr<IO::Stream>& responseContentStream);
    /// write one swapchain backbuffer as an image
    Http::HttpStatus::Code WriteFramebuffer(const Util::String& windowIndex, const Util::String& imageIndex, const Util::String& fileFormat, const Ptr<IO::Stream>& responseContentStream);
    /// write one texture mip as an image
    Http::HttpStatus::Code WriteTextureImage(const Util::String& textureId, const Util::String& mipLevel, const Util::String& fileFormat, const Ptr<IO::Stream>& responseContentStream);
};

} // namespace Debug
//------------------------------------------------------------------------------
#endif
