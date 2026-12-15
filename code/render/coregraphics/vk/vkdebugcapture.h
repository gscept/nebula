#pragma once
//------------------------------------------------------------------------------
/**
    @class Vulkan debug capture helpers

    Copies images that live on the GPU into CPU memory and writes them into a
    stream as a viewable image file (png by default).

    The captures run as their own small GPU submission. They are meant to be
    called between frames, and they block the calling thread until the copy has finished.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "coregraphics/config.h"
#include "coregraphics/imagefileformat.h"
#include "coregraphics/pixelformat.h"
#include "coregraphics/swapchain.h"
#include "coregraphics/texture.h"
#include "io/stream.h"

namespace Vulkan
{

/// What a swapchain's backbuffers look like, for listing them on a web page
struct DebugSwapchainInfo
{
    DebugSwapchainInfo() : numImages(0), lastPresented(0), width(0), height(0), format(CoreGraphics::PixelFormat::InvalidPixelFormat) {}
    IndexT numImages;
    IndexT lastPresented;   // which image index went to the screen most recently
    uint width;
    uint height;
    CoreGraphics::PixelFormat::Code format;
};

/// Collect size, format and image indices of a swapchain
bool DebugGetSwapchainInfo(const CoreGraphics::SwapchainId id, DebugSwapchainInfo& outInfo);

/// Copy one swapchain backbuffer into the stream as an image file. Returns false and fills outError if the image can't be captured
bool DebugCaptureSwapchainImage(const CoreGraphics::SwapchainId id, IndexT imageIndex, const Ptr<IO::Stream>& outStream, CoreGraphics::ImageFileFormat::Code fileFormat, Util::String& outError);

/// Copy the region of the swapchain image that was presented last into the stream. A zero sized area captures the whole image
bool DebugCaptureScreenshot(const CoreGraphics::SwapchainId id, IndexT x, IndexT y, IndexT width, IndexT height, const Ptr<IO::Stream>& outStream, CoreGraphics::ImageFileFormat::Code fileFormat, Util::String& outError);

/// Copy one mip level into the stream as an image file. Cube, array and volume
/// images show their first face, layer or slice
bool DebugCaptureTexture(const CoreGraphics::TextureId id, IndexT mip, const Ptr<IO::Stream>& outStream, CoreGraphics::ImageFileFormat::Code fileFormat, Util::String& outError);

/// Says if a texture can be copied out as a picture at all, outReason tells why not.
/// This is the same test DebugCaptureTexture does before it starts the copy
bool DebugTextureCanShow(const CoreGraphics::TextureId id, const IndexT mip, Util::String& outReason);

} // namespace Vulkan
//------------------------------------------------------------------------------
