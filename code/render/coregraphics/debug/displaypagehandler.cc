//------------------------------------------------------------------------------
//  displaypagehandler.cc
//  (C) 2007 Radon Labs GmbH
//  (C) 2013-2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------

#include "coregraphics/debug/displaypagehandler.h"
#include "coregraphics/displaydevice.h"
#include "coregraphics/graphicsdevice.h"
#include "coregraphics/window.h"
#include "coregraphics/swapchain.h"
#include "coregraphics/texture.h"
#include "coregraphics/buffer.h"
#include "http/html/htmlpagewriter.h"

#if __VULKAN__
#include "coregraphics/vk/vkdebugcapture.h"
#endif

namespace Debug
{
__ImplementClass(Debug::DisplayPageHandler, 'DDPH', Http::HttpRequestHandler);

using namespace CoreGraphics;
using namespace Http;
using namespace Util;
using namespace IO;

//------------------------------------------------------------------------------
/**
*/
DisplayPageHandler::DisplayPageHandler()
{
    this->SetName("Display");
    this->SetDesc("show display, backbuffer and graphics resource information");
    this->SetRootLocation("display");
}

//------------------------------------------------------------------------------
/**
    The image file type to use for a request. Anything that isn't explicitly
    asked for as jpg falls back to png, since that is what always works.
*/
static ImageFileFormat::Code
RequestedImageFormat(const String& fileFormat)
{
    ImageFileFormat::Code format = ImageFileFormat::FromString(fileFormat);
    if (ImageFileFormat::JPG == format)
        return ImageFileFormat::JPG;
    return ImageFileFormat::PNG;
}

//------------------------------------------------------------------------------
/**
    Short readable name for a texture type, for the resource table.
*/
static const char*
TextureTypeName(const TextureType type)
{
    switch (type)
    {
    case Texture1D:       return "1D";
    case Texture1DArray:  return "1D array";
    case Texture2D:       return "2D";
    case Texture2DArray:  return "2D array";
    case Texture3D:       return "3D";
    case TextureCube:     return "cube";
    case TextureCubeArray: return "cube array";
    default:              return "?";
    }
}

//------------------------------------------------------------------------------
/**
    The windows the graphics layer knows about. Windows are created through the
    graphics device, not through the display device, so the tracked list is what
    knows about every window, including the extra ones an editor makes.
*/
static Array<WindowId>
GetWindowList()
{
    Array<WindowId> windows;
#ifdef WITH_NEBULA_EDITOR
    windows = WindowGetCreated();
#endif
    if (InvalidWindowId != MainWindow && InvalidIndex == windows.FindIndex(MainWindow))
        windows.Append(MainWindow);
    return windows;
}

//------------------------------------------------------------------------------
/**
*/
void
DisplayPageHandler::HandleRequest(const Ptr<Http::HttpRequest>& request)
{
    n_assert(HttpMethod::Get == request->GetMethod());
    const URI& uri = request->GetURI();
    const String path = uri.LocalPath();
    const Dictionary<String, String> query = uri.ParseQuery();

    // image endpoints answer with the picture itself, not a page
    if (String::MatchPattern(path, "*/screenshot*"))
    {
        request->SetStatus(this->WriteScreenshot(query.Contains("fmt") ? query["fmt"] : "png", request->GetResponseContentStream()));
        return;
    }
#if __VULKAN__
    else if (String::MatchPattern(path, "*/framebuffer*"))
    {
        const String windowIndex = query.Contains("window") ? query["window"] : "0";
        const String imageIndex = query.Contains("image") ? query["image"] : "0";
        request->SetStatus(this->WriteFramebuffer(windowIndex, imageIndex, query.Contains("fmt") ? query["fmt"] : "png", request->GetResponseContentStream()));
        return;
    }
    else if (String::MatchPattern(path, "*/texture*"))
    {
        const String textureId = query.Contains("view") ? query["view"] : "";
        const String mipLevel = query.Contains("mip") ? query["mip"] : "0";
        request->SetStatus(this->WriteTextureImage(textureId, mipLevel, query.Contains("fmt") ? query["fmt"] : "png", request->GetResponseContentStream()));
        return;
    }
#endif

    // no image asked for, write the overview page
    Ptr<HtmlPageWriter> htmlWriter = HtmlPageWriter::Create();
    htmlWriter->SetStream(request->GetResponseContentStream());
    htmlWriter->SetTitle("Nebula Display Info");
    if (!htmlWriter->Open())
    {
        request->SetStatus(HttpStatus::InternalServerError);
        return;
    }

    DisplayDevice* disp = DisplayDevice::Instance();

    htmlWriter->Element(HtmlElement::Heading1, "Display");
    htmlWriter->AddAttr("href", "/index.html");
    htmlWriter->Element(HtmlElement::Anchor, "Home");
    htmlWriter->LineBreak();
    htmlWriter->Text(
        "Images are copied out of graphics memory when the page loads them, "
        "so what is shown reflects the frame that was running when the page was requested.");

    // the main window screenshot, loaded straight into the page
    htmlWriter->Element(HtmlElement::Heading2, "Screenshot");
    htmlWriter->AddAttr("src", "/display/screenshot");
    htmlWriter->Element(HtmlElement::Image, "");
    htmlWriter->LineBreak();
    htmlWriter->AddAttr("href", "/display/screenshot?fmt=png");
    htmlWriter->Element(HtmlElement::Anchor, "png");
    htmlWriter->Text(" | ");
    htmlWriter->AddAttr("href", "/display/screenshot?fmt=jpg");
    htmlWriter->Element(HtmlElement::Anchor, "jpg");

    // one section per window, with its swapchain backbuffers
    const Array<WindowId> windows = GetWindowList();
    if (windows.Size() > 0)
    {
        htmlWriter->Element(HtmlElement::Heading2, "Windows");
        IndexT i;
        for (i = 0; i < windows.Size(); i++)
        {
            this->WriteWindow(windows[i], i, htmlWriter);
        }
    }
    else
    {
        htmlWriter->Text("No windows are open, so there is nothing to show.");
    }

    // all textures and buffers the graphics device holds
    this->WriteTextures(htmlWriter);
    this->WriteBuffers(htmlWriter);

    this->WriteAdapterInfo(Adapter::Primary, htmlWriter);

    htmlWriter->Close();
    request->SetStatus(HttpStatus::OK);
}

//------------------------------------------------------------------------------
/**
    Window properties, plus a table of its swapchain backbuffers. A swapchain
    rotates through its images, so only the one marked as last presented shows
    what the monitor can see right now, the others hold older frames.
*/
void
DisplayPageHandler::WriteWindow(const WindowId window, const IndexT windowIndex, const Ptr<HtmlPageWriter>& htmlWriter)
{
    htmlWriter->Element(HtmlElement::Heading3, String::Sprintf("Window %d: %s", windowIndex, WindowGetTitle(window).Value()));

    String str;
    const Math::int2 size = WindowGetSize(window);
    htmlWriter->Begin(HtmlElement::Table);
        htmlWriter->Begin(HtmlElement::TableRow);
            htmlWriter->Element(HtmlElement::TableData, "Size:");
            str.Format("%d x %d", size.x, size.y);
            htmlWriter->Element(HtmlElement::TableData, str);
        htmlWriter->End(HtmlElement::TableRow);
        htmlWriter->Begin(HtmlElement::TableRow);
            htmlWriter->Element(HtmlElement::TableData, "Fullscreen:");
            htmlWriter->Element(HtmlElement::TableData, WindowIsFullscreen(window) ? "Yes" : "No");
        htmlWriter->End(HtmlElement::TableRow);
    htmlWriter->End(HtmlElement::Table);

#if __VULKAN__
    const SwapchainId swapchain = WindowGetSwapchain(window);
    Vulkan::DebugSwapchainInfo info;
    if (Vulkan::DebugGetSwapchainInfo(swapchain, info))
    {
        str.Format("Swapchain: %d backbuffers, %d x %d, format %s",
            info.numImages, info.width, info.height, PixelFormat::ToString(info.format).AsCharPtr());
        htmlWriter->Element(HtmlElement::Heading4, str);

        htmlWriter->AddAttr("border", "1");
        htmlWriter->Begin(HtmlElement::Table);
        htmlWriter->AddAttr("bgcolor", "lightsteelblue");
        htmlWriter->Begin(HtmlElement::TableRow);
            htmlWriter->Element(HtmlElement::TableHeader, "Backbuffer");
            htmlWriter->Element(HtmlElement::TableHeader, "Shown now?");
            htmlWriter->Element(HtmlElement::TableHeader, "Inspect");
        htmlWriter->End(HtmlElement::TableRow);
        IndexT img;
        for (img = 0; img < info.numImages; img++)
        {
            htmlWriter->Begin(HtmlElement::TableRow);
                htmlWriter->Element(HtmlElement::TableData, String::FromInt(img));
                htmlWriter->Element(HtmlElement::TableData, img == info.lastPresented ? "yes" : "");
                htmlWriter->Begin(HtmlElement::TableData);
                htmlWriter->AddAttr("href", String::Sprintf("/display/framebuffer?window=%d&image=%d", windowIndex, img));
                htmlWriter->Element(HtmlElement::Anchor, "image");
                htmlWriter->End(HtmlElement::TableData);
            htmlWriter->End(HtmlElement::TableRow);
        }
        htmlWriter->End(HtmlElement::Table);
    }
#endif
}

//------------------------------------------------------------------------------
/**
    List every texture the graphics device has. Most offscreen render targets
    (framebuffers in older terms) are plain textures in this engine, so this
    table also covers those.
*/
void
DisplayPageHandler::WriteTextures(const Ptr<HtmlPageWriter>& htmlWriter)
{
    htmlWriter->Element(HtmlElement::Heading2, "Textures and render targets");
#if __VULKAN__ && defined(WITH_NEBULA_EDITOR)
    const Array<TextureId>& textures = TextureGetCreated();
    htmlWriter->Text(String::Sprintf("%d textures created (list needs the editor build flag).", textures.Size()));

    String str;
    htmlWriter->AddAttr("border", "1");
    htmlWriter->Begin(HtmlElement::Table);
    htmlWriter->AddAttr("bgcolor", "lightsteelblue");
    htmlWriter->Begin(HtmlElement::TableRow);
        htmlWriter->Element(HtmlElement::TableHeader, "Id");
        htmlWriter->Element(HtmlElement::TableHeader, "Name");
        htmlWriter->Element(HtmlElement::TableHeader, "Type");
        htmlWriter->Element(HtmlElement::TableHeader, "Width");
        htmlWriter->Element(HtmlElement::TableHeader, "Height");
        htmlWriter->Element(HtmlElement::TableHeader, "Depth");
        htmlWriter->Element(HtmlElement::TableHeader, "Mips");
        htmlWriter->Element(HtmlElement::TableHeader, "Samples");
        htmlWriter->Element(HtmlElement::TableHeader, "Format");
        htmlWriter->Element(HtmlElement::TableHeader, "Inspect");
    htmlWriter->End(HtmlElement::TableRow);

    IndexT i;
    for (i = 0; i < textures.Size(); i++)
    {
        const TextureId tex = textures[i];

        const TextureDimensions dims = TextureGetDimensions(tex);
        const StringAtom name = TextureGetName(tex);

        htmlWriter->Begin(HtmlElement::TableRow);
            htmlWriter->Element(HtmlElement::TableData, String::FromInt((int)tex.id));
            htmlWriter->Element(HtmlElement::TableData, name.IsValid() ? name.Value() : "");
            htmlWriter->Element(HtmlElement::TableData, TextureTypeName(TextureGetType(tex)));
            htmlWriter->Element(HtmlElement::TableData, String::FromInt((int)dims.width));
            htmlWriter->Element(HtmlElement::TableData, String::FromInt((int)dims.height));
            htmlWriter->Element(HtmlElement::TableData, String::FromInt((int)dims.depth));
            htmlWriter->Element(HtmlElement::TableData, String::FromInt((int)TextureGetNumMips(tex)));
            htmlWriter->Element(HtmlElement::TableData, String::FromInt((int)TextureGetNumSamples(tex)));
            htmlWriter->Element(HtmlElement::TableData, PixelFormat::ToString(TextureGetPixelFormat(tex)));
            htmlWriter->Begin(HtmlElement::TableData);
#if __VULKAN__
            // only offer a picture for textures that can actually be copied out,
            // the reason goes into the table for the ones that can't
            String reason;
            if (Vulkan::DebugTextureCanShow(tex, 0, reason))
            {
                htmlWriter->AddAttr("href", String::Sprintf("/display/texture?view=%d", (int)tex.id));
                htmlWriter->Element(HtmlElement::Anchor, "image");
            }
            else
            {
                htmlWriter->Text(reason);
            }
#else
            htmlWriter->Text("no capture path");
#endif
            htmlWriter->End(HtmlElement::TableData);
        htmlWriter->End(HtmlElement::TableRow);
    }
    htmlWriter->End(HtmlElement::Table);
#else
    htmlWriter->Text("Texture listing is only available in Vulkan editor builds.");
#endif
}

//------------------------------------------------------------------------------
/**
    List every buffer the graphics device has, as name and size information.
    Buffer contents are plain bytes without a picture meaning, so they are not shown.
*/
void
DisplayPageHandler::WriteBuffers(const Ptr<HtmlPageWriter>& htmlWriter)
{
    htmlWriter->Element(HtmlElement::Heading2, "Buffers");
#if __VULKAN__ && defined(WITH_NEBULA_EDITOR)
    const Array<BufferId>& buffers = BufferGetCreated();
    htmlWriter->Text(String::Sprintf("%d buffers created.", buffers.Size()));

    String str;
    htmlWriter->AddAttr("border", "1");
    htmlWriter->Begin(HtmlElement::Table);
    htmlWriter->AddAttr("bgcolor", "lightsteelblue");
    htmlWriter->Begin(HtmlElement::TableRow);
        htmlWriter->Element(HtmlElement::TableHeader, "Id");
        htmlWriter->Element(HtmlElement::TableHeader, "Name");
        htmlWriter->Element(HtmlElement::TableHeader, "Bytes");
        htmlWriter->Element(HtmlElement::TableHeader, "Access");
        htmlWriter->Element(HtmlElement::TableHeader, "Usage flags");
    htmlWriter->End(HtmlElement::TableRow);

    IndexT i;
    for (i = 0; i < buffers.Size(); i++)
    {
        const BufferId buf = buffers[i];
        const BufferAccessMode mode = BufferGetAccessMode(buf);
        const char* modeName = "unknown";
        switch (mode)
        {
        case DeviceLocal:    modeName = "device local"; break;
        case HostLocal:      modeName = "host local"; break;
        case HostCached:     modeName = "host cached"; break;
        case DeviceAndHost:  modeName = "device and host"; break;
        }

        htmlWriter->Begin(HtmlElement::TableRow);
            htmlWriter->Element(HtmlElement::TableData, String::FromInt((int)buf.id));
            const StringAtom name = BufferGetName(buf);
            htmlWriter->Element(HtmlElement::TableData, name.IsValid() ? name.Value() : "");
            htmlWriter->Element(HtmlElement::TableData, String::Sprintf("%llu", (unsigned long long)BufferGetByteSize(buf)));
            htmlWriter->Element(HtmlElement::TableData, modeName);
            htmlWriter->Element(HtmlElement::TableData, String::Sprintf("0x%llx", (unsigned long long)(uint64_t)BufferGetType(buf)));
        htmlWriter->End(HtmlElement::TableRow);
    }
    htmlWriter->End(HtmlElement::Table);
#else
    htmlWriter->Text("Buffer listing is only available in Vulkan editor builds.");
#endif
}

//------------------------------------------------------------------------------
/**
    Write information about adapter to web page.
*/
void
DisplayPageHandler::WriteAdapterInfo(Adapter::Code adapter, const Ptr<HtmlPageWriter>& htmlWriter)
{
    DisplayDevice* disp = DisplayDevice::Instance();
    if (nullptr != disp && disp->AdapterExists(adapter))
    {
        String str;
        htmlWriter->Element(HtmlElement::Heading3, "Adapter: " + Adapter::ToString(adapter));
        AdapterInfo info = disp->GetAdapterInfo(adapter);
        htmlWriter->Element(HtmlElement::Heading4, "Adapter Info:");
        htmlWriter->Begin(HtmlElement::Table);
            htmlWriter->Begin(HtmlElement::TableRow);
                htmlWriter->Element(HtmlElement::TableData, "Current Mode:");
                DisplayMode curMode = disp->GetCurrentAdapterDisplayMode(adapter);
                str.Format("%d x %d %s", curMode.GetWidth(), curMode.GetHeight(), PixelFormat::ToString(curMode.GetPixelFormat()).AsCharPtr());
                htmlWriter->Element(HtmlElement::TableData, str);
            htmlWriter->End(HtmlElement::TableRow);
            htmlWriter->Begin(HtmlElement::TableRow);
                htmlWriter->Element(HtmlElement::TableData, "Driver Name:");
                htmlWriter->Element(HtmlElement::TableData, info.GetDriverName());
            htmlWriter->End(HtmlElement::TableRow);
            htmlWriter->Begin(HtmlElement::TableRow);
                htmlWriter->Element(HtmlElement::TableData, "Description:");
                htmlWriter->Element(HtmlElement::TableData, info.GetDescription());
            htmlWriter->End(HtmlElement::TableRow);
            htmlWriter->Begin(HtmlElement::TableRow);
                htmlWriter->Element(HtmlElement::TableData, "Device Name:");
                htmlWriter->Element(HtmlElement::TableData, info.GetDeviceName());
            htmlWriter->End(HtmlElement::TableRow);
            htmlWriter->Begin(HtmlElement::TableRow);
                htmlWriter->Element(HtmlElement::TableData, "Vendor Id:");
                htmlWriter->Element(HtmlElement::TableData, String::Hex((uint32_t)info.GetVendorId()));
            htmlWriter->End(HtmlElement::TableRow);
            htmlWriter->Begin(HtmlElement::TableRow);
                htmlWriter->Element(HtmlElement::TableData, "Device Id:");
                htmlWriter->Element(HtmlElement::TableData, String::Hex((uint32_t)info.GetDeviceId()));
            htmlWriter->End(HtmlElement::TableRow);
            htmlWriter->Begin(HtmlElement::TableRow);
                htmlWriter->Element(HtmlElement::TableData, "Revision:");
                htmlWriter->Element(HtmlElement::TableData, String::FromInt(info.GetRevision()));
            htmlWriter->End(HtmlElement::TableRow);
        htmlWriter->End(HtmlElement::Table);

        // enumerate display modes
        htmlWriter->Element(HtmlElement::Heading4, "Adapter Display Modes:");
        htmlWriter->Begin(HtmlElement::UnorderedList);
        uint pixelFormat;
        for (pixelFormat = 0; pixelFormat < PixelFormat::NumPixelFormats; pixelFormat++)
        {
            Array<DisplayMode> modes = disp->GetAvailableDisplayModes(adapter, PixelFormat::Code(pixelFormat));
            if (modes.Size() > 0)
            {
                htmlWriter->Element(HtmlElement::ListItem, PixelFormat::ToString(PixelFormat::Code(pixelFormat)));
                htmlWriter->Begin(HtmlElement::UnorderedList);
                IndexT modeIndex;
                for (modeIndex = 0; modeIndex < modes.Size(); modeIndex++)
                {
                    str.Format("%d x %d @ %d hz", modes[modeIndex].GetWidth(), modes[modeIndex].GetHeight(), modes[modeIndex].GetRefreshRate());
                    htmlWriter->Element(HtmlElement::ListItem, str);
                }
                htmlWriter->End(HtmlElement::UnorderedList);
            }
        }
        htmlWriter->End(HtmlElement::UnorderedList);
    }
}

//------------------------------------------------------------------------------
/**
*/
HttpStatus::Code
DisplayPageHandler::WriteScreenshot(const String& fileFormat, const Ptr<IO::Stream>& responseContentStream)
{
    ImageFileFormat::Code fmt = ImageFileFormat::FromString(fileFormat);
    if (ImageFileFormat::InvalidImageFileFormat == fmt)
    {
        fmt = ImageFileFormat::PNG;
    }
    if (CoreGraphics::ImageFileFormat::InvalidImageFileFormat == CoreGraphics::SaveScreenshot(fmt, responseContentStream))
    {
        return HttpStatus::InternalServerError;
    }
    return HttpStatus::OK;
}

//------------------------------------------------------------------------------
/**
*/
HttpStatus::Code
DisplayPageHandler::WriteFramebuffer(const String& windowIndex, const String& imageIndex, const String& fileFormat, const Ptr<IO::Stream>& responseContentStream)
{
#if __VULKAN__
    const IndexT win = windowIndex.AsInt();
    const Array<WindowId> windows = GetWindowList();
    if (win < 0 || win >= windows.Size())
    {
        return HttpStatus::NotFound;
    }
    const SwapchainId swapchain = WindowGetSwapchain(windows[win]);

    Util::String error;
    if (Vulkan::DebugCaptureSwapchainImage(swapchain, imageIndex.AsInt(), responseContentStream, RequestedImageFormat(fileFormat), error))
    {
        return HttpStatus::OK;
    }

    // the http layer writes its own answer for a failed status, so the reason
    // for the failure goes to the log instead
    n_warning("Display page: backbuffer %d of window %d not shown: %s\n", imageIndex.AsInt(), win, error.AsCharPtr());
    return HttpStatus::NotFound;
#else
    return HttpStatus::NotFound;
#endif
}

//------------------------------------------------------------------------------
/**
*/
HttpStatus::Code
DisplayPageHandler::WriteTextureImage(const String& textureId, const String& mipLevel, const String& fileFormat, const Ptr<IO::Stream>& responseContentStream)
{
#if __VULKAN__
    if (textureId.IsEmpty())
    {
        return HttpStatus::NotFound;
    }
    const TextureId tex((Ids::Id32)textureId.AsInt());

    Util::String error;
    if (Vulkan::DebugCaptureTexture(tex, mipLevel.AsInt(), responseContentStream, RequestedImageFormat(fileFormat), error))
    {
        return HttpStatus::OK;
    }

    n_warning("Display page: texture %d not shown: %s\n", (int)tex.id, error.AsCharPtr());
    return HttpStatus::NotFound;
#else
    return HttpStatus::NotFound;
#endif
}

} // namespace Debug
