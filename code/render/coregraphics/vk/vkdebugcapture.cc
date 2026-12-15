//------------------------------------------------------------------------------
//  vkdebugcapture.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "vkdebugcapture.h"
#include "vkloader.h"
#include "vkbuffer.h"
#include "vkcommandbuffer.h"
#include "vkswapchain.h"
#include "vktexture.h"
#include "vktypes.h"
#include "coregraphics/buffer.h"
#include "coregraphics/commandbuffer.h"
#include "coregraphics/fence.h"
#include "coregraphics/graphicsdevice.h"
#include "coregraphics/texture.h"
#include "stb_image_write.h"

namespace Vulkan
{

using namespace CoreGraphics;

//------------------------------------------------------------------------------
/**
*/
static PixelFormat::Code
VkFormatToPixelFormat(const VkFormat format)
{
    switch (format)
    {
    case VK_FORMAT_R8G8B8A8_UNORM:    return PixelFormat::R8G8B8A8;
    case VK_FORMAT_R8G8B8A8_SRGB:     return PixelFormat::SRGBA8;
    case VK_FORMAT_B8G8R8A8_UNORM:    return PixelFormat::B8G8R8A8;
    case VK_FORMAT_B8G8R8A8_SRGB:     return PixelFormat::B8G8R8A8;
    case VK_FORMAT_B8G8R8_UNORM:      return PixelFormat::B8G8R8;
    case VK_FORMAT_R8_UNORM:          return PixelFormat::R8;
    default:                          return PixelFormat::InvalidPixelFormat;
    }
}

//------------------------------------------------------------------------------
/**
*/
struct StbWriteContext
{
    Ptr<IO::Stream> stream;
};

static void
StbWriteToStream(void* context, void* data, int size)
{
    StbWriteContext* ctx = (StbWriteContext*)context;
    ctx->stream->Write(data, (SizeT)size);
}

//------------------------------------------------------------------------------
/**
*/
static uint
ViewableTexelSize(const PixelFormat::Code format)
{
    switch (format)
    {
    case PixelFormat::R8G8B8A8:
    case PixelFormat::SRGBA8:
    case PixelFormat::R8G8B8X8:
    case PixelFormat::B8G8R8A8:
    case PixelFormat::R16G16F:
    case PixelFormat::R11G11B10F:
    case PixelFormat::R32F:
    case PixelFormat::R32:
        return 4;
    case PixelFormat::R8G8B8:
    case PixelFormat::B8G8R8:
        return 3;
    case PixelFormat::R8:
        return 1;
    case PixelFormat::R16:
    case PixelFormat::R16F:
        return 2;
    case PixelFormat::R16G16B16A16:
    case PixelFormat::R16G16B16A16F:
        return 8;
    case PixelFormat::R32G32B32A32F:
        return 16;
    default:
        return 0;
    }
}

//------------------------------------------------------------------------------
/**
    Unsigned 11 bit and 10 bit floats, the parts of a R11G11B10F texel. They are
    built like a half float, but without a sign bit and with a shorter fraction.
*/
static float
UFloatToFloat(const uint32_t v, const uint32_t fracBits)
{
    const uint32_t fracMask = (1u << fracBits) - 1;
    const uint32_t frac = v & fracMask;
    const uint32_t exp = (v >> fracBits) & 0x1F;

    union { uint32_t u; float f; } asFloat;
    if (0 == exp)
    {
        if (0 == frac)
        {
            asFloat.u = 0;
        }
        else
        {
            // a subnormal number has no hidden bit, shift one into place
            uint32_t f = frac;
            uint32_t shifts = 0;
            while (0 == (f & (1u << fracBits)))
            {
                f <<= 1;
                ++shifts;
            }
            asFloat.u = ((uint32_t)(128 - 15 - shifts) << 23) | ((f & fracMask) << (23 - fracBits));
        }
    }
    else
    {
        asFloat.u = ((exp + (127 - 15)) << 23) | (frac << (23 - fracBits));
    }
    return asFloat.f;
}

//------------------------------------------------------------------------------
/**
    16 bit float to 32 bit float. Render targets are often half float, and the
    picture is only useful if those numbers are read as numbers.
*/
static float
HalfToFloat(const uint16_t h)
{
    const float value = UFloatToFloat(h & 0x7FFF, 10);
    return (0 != (h & 0x8000)) ? -value : value;
}

//------------------------------------------------------------------------------
/**
*/
struct Rgba8
{
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
};

/// A number in 0..1 becomes a byte, numbers outside that range are cut off
static inline uint8_t
ToByte(const float f)
{
    return (uint8_t)(Math::clamp(f, 0.0f, 1.0f) * 255.0f);
}

//------------------------------------------------------------------------------
/**
*/
static Rgba8
DecodeTexel(const byte* src, const PixelFormat::Code format, const float r32Scale)
{
    Rgba8 out;
    out.r = 0;
    out.g = 0;
    out.b = 0;
    out.a = 255;

    switch (format)
    {
    case PixelFormat::R8G8B8A8:
    case PixelFormat::SRGBA8:
        out.r = src[0];
        out.g = src[1];
        out.b = src[2];
        out.a = src[3];
        break;
    case PixelFormat::R8G8B8X8:
        // the X channel holds no useful alpha, the picture is opaque
        out.r = src[0];
        out.g = src[1];
        out.b = src[2];
        break;
    case PixelFormat::B8G8R8A8:
        out.r = src[2];
        out.g = src[1];
        out.b = src[0];
        out.a = src[3];
        break;
    case PixelFormat::R8G8B8:
        out.r = src[0];
        out.g = src[1];
        out.b = src[2];
        break;
    case PixelFormat::B8G8R8:
        out.r = src[2];
        out.g = src[1];
        out.b = src[0];
        break;
    case PixelFormat::R8:
        out.r = out.g = out.b = src[0];
        break;
    case PixelFormat::R16:
        out.r = out.g = out.b = (uint8_t)(((const uint16_t*)src)[0] >> 8);
        break;
    case PixelFormat::R16F:
        out.r = out.g = out.b = ToByte(HalfToFloat(((const uint16_t*)src)[0]));
        break;
    case PixelFormat::R16G16F:
        out.r = ToByte(HalfToFloat(((const uint16_t*)src)[0]));
        out.g = ToByte(HalfToFloat(((const uint16_t*)src)[1]));
        break;
    case PixelFormat::R16G16B16A16:
        out.r = (uint8_t)(((const uint16_t*)src)[0] >> 8);
        out.g = (uint8_t)(((const uint16_t*)src)[1] >> 8);
        out.b = (uint8_t)(((const uint16_t*)src)[2] >> 8);
        out.a = (uint8_t)(((const uint16_t*)src)[3] >> 8);
        break;
    case PixelFormat::R16G16B16A16F:
        out.r = ToByte(HalfToFloat(((const uint16_t*)src)[0]));
        out.g = ToByte(HalfToFloat(((const uint16_t*)src)[1]));
        out.b = ToByte(HalfToFloat(((const uint16_t*)src)[2]));
        out.a = ToByte(HalfToFloat(((const uint16_t*)src)[3]));
        break;
    case PixelFormat::R32F:
        out.r = out.g = out.b = ToByte(((const float*)src)[0]);
        break;
    case PixelFormat::R32:
        // a whole number used as a mask or index buffer. The encoder passes a
        // scale taken from the biggest number in the image, so the whole 32 bit
        // range becomes the whole 0..255 range of the picture
        out.r = out.g = out.b = (uint8_t)Math::min((float)(((const uint32_t*)src)[0]) * r32Scale, 255.0f);
        break;
    case PixelFormat::R11G11B10F:
        {
            // three unsigned floats packed into one 32 bit number, the two
            // wider channels keep six bits of fraction, the last one five
            const uint32_t packed = ((const uint32_t*)src)[0];
            out.r = ToByte(UFloatToFloat(packed & 0x7FF, 6));
            out.g = ToByte(UFloatToFloat((packed >> 11) & 0x7FF, 6));
            out.b = ToByte(UFloatToFloat((packed >> 22) & 0x3FF, 5));
        }
        break;
    case PixelFormat::R32G32B32A32F:
        out.r = ToByte(((const float*)src)[0]);
        out.g = ToByte(((const float*)src)[1]);
        out.b = ToByte(((const float*)src)[2]);
        out.a = ToByte(((const float*)src)[3]);
        break;
    }
    return out;
}

//------------------------------------------------------------------------------
/**
*/
static bool
EncodeCopiedImage(const byte* bytes, const IndexT width, const IndexT height, const PixelFormat::Code format, const ImageFileFormat::Code fileFormat, const Ptr<IO::Stream>& outStream, Util::String& outError)
{
    const ImageFileFormat::Code writeFormat = (ImageFileFormat::JPG == fileFormat) ? ImageFileFormat::JPG : ImageFileFormat::PNG;

    const uint texelSize = ViewableTexelSize(format);
    if (0 == texelSize)
    {
        outError.Format("this pixel format can't be turned into a picture: %s", PixelFormat::ToString(format).AsCharPtr());
        return false;
    }

    // for one channel 32 bit whole numbers, find the biggest number in the
    // image so the picture uses the full brightness range it has available
    float r32Scale = 0.0f;
    if (PixelFormat::R32 == format)
    {
        uint32_t maxValue = 0;
        for (IndexT i = 0; i < width * height; i++)
        {
            const uint32_t value = ((const uint32_t*)(bytes + (SizeT)i * texelSize))[0];
            if (value > maxValue)
                maxValue = value;
        }
        if (0 != maxValue)
            r32Scale = 255.0f / (float)maxValue;
    }

    Util::Array<Rgba8> pixels;
    pixels.Resize((SizeT)width * height);
    for (IndexT i = 0; i < width * height; i++)
    {
        pixels[i] = DecodeTexel(bytes + (SizeT)i * texelSize, format, r32Scale);
    }

    const bool openedHere = !outStream->IsOpen();
    if (openedHere)
    {
        outStream->SetAccessMode(IO::Stream::WriteAccess);
        if (!outStream->Open())
        {
            outError = "the answer stream could not be opened";
            return false;
        }
    }

    StbWriteContext ctx;
    ctx.stream = outStream;

    int res = 0;
    if (ImageFileFormat::JPG == writeFormat)
    {
        res = stbi_write_jpg_to_func(StbWriteToStream, &ctx, width, height, 4, pixels.Begin(), 90);
        outStream->SetMediaType(IO::MediaType("image/jpeg"));
    }
    else
    {
        res = stbi_write_png_to_func(StbWriteToStream, &ctx, width, height, 4, pixels.Begin(), 0);
        outStream->SetMediaType(IO::MediaType("image/png"));
    }

    if (openedHere)
        outStream->Close();

    if (0 == res)
    {
        outError = "the image writer failed";
        return false;
    }
    return true;
}

//------------------------------------------------------------------------------
/**
*/
static bool
CaptureVkImage(const VkImage image, const IndexT mip, const PixelFormat::Code format, const CoreGraphics::QueueType queueType, const VkImageLayout knownLayout, const IndexT regionX, const IndexT regionY, const IndexT regionWidth, const IndexT regionHeight, const Ptr<IO::Stream>& outStream, const ImageFileFormat::Code fileFormat, Util::String& outError)
{
    const uint texelSize = ViewableTexelSize(format);
    if (0 == texelSize)
    {
        outError.Format("this pixel format can't be shown as a picture: %s", PixelFormat::ToString(format).AsCharPtr());
        return false;
    }

    // staging buffer that the copy writes into and the cpu reads back
    const uint64_t byteSize = (uint64_t)regionWidth * regionHeight * texelSize;
    BufferCreateInfo bufInfo;
    bufInfo.name = "DebugCaptureReadbackBuffer"_atm;
    bufInfo.size = 1;
    bufInfo.elementSize = byteSize;
    bufInfo.byteSize = byteSize;
    bufInfo.mode = BufferAccessMode::HostCached;
    bufInfo.usageFlags = BufferUsage::TransferDestination;
    const BufferId staging = CreateBuffer(bufInfo);

    // a short lived command pool and buffer, used for this single copy only
    CmdBufferPoolCreateInfo poolInfo;
    poolInfo.queue = queueType;
    poolInfo.resetable = false;
    poolInfo.shortlived = true;
    const CmdBufferPoolId pool = CreateCmdBufferPool(poolInfo);

    CmdBufferCreateInfo cmdInfo;
    cmdInfo.pool = pool;
    cmdInfo.usage = queueType;
    cmdInfo.queryTypes = CmdBufferQueryBits::NoQueries;
    const CmdBufferId cmdBuf = CreateCmdBuffer(cmdInfo);

    CmdBufferBeginInfo beginInfo;
    beginInfo.submitOnce = true;
    beginInfo.submitDuringPass = false;
    beginInfo.resubmittable = false;
    CmdBeginRecord(cmdBuf, beginInfo);

    const VkCommandBuffer vkBuf = CmdBufferGetVk(cmdBuf.id);
    const VkImageSubresourceRange subresRange = { VK_IMAGE_ASPECT_COLOR_BIT, (uint32_t)mip, 1, 0, 1 };

    // into a layout the copy is allowed to read from
    VkImageMemoryBarrier toTransfer =
    {
        VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr,
        0, VK_ACCESS_TRANSFER_READ_BIT,
        knownLayout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED,
        image,
        subresRange
    };
    vkCmdPipelineBarrier(vkBuf, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &toTransfer);

    VkBufferImageCopy region =
    {
        0,                              // bufferOffset
        (uint32_t)regionWidth,          // bufferRowLength, in texels
        0,                              // bufferImageHeight, 0 means tightly packed
        { VK_IMAGE_ASPECT_COLOR_BIT, (uint32_t)mip, 0, 1 },
        { (int32_t)regionX, (int32_t)regionY, 0 },
        { (uint32_t)regionWidth, (uint32_t)regionHeight, 1 }
    };
    vkCmdCopyImageToBuffer(vkBuf, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, BufferGetVk(staging), 1, &region);

    if (VK_IMAGE_LAYOUT_UNDEFINED != knownLayout)
    {
        VkImageMemoryBarrier fromTransfer =
        {
            VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr,
            VK_ACCESS_TRANSFER_READ_BIT, 0,
            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, knownLayout,
            VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED,
            image,
            subresRange
        };
        vkCmdPipelineBarrier(vkBuf, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &fromTransfer);
    }

    CmdEndRecord(cmdBuf);

    const FenceCreateInfo fenceInfo{ false };
    const FenceId fence = CreateFence(fenceInfo);
    SubmitCommandBufferImmediate(cmdBuf, queueType, fence);
    const bool fenceOk = FenceWait(fence, FENCE_WAIT_FOREVER);

    bool captured = false;
    if (fenceOk)
    {
        BufferInvalidate(staging);
        const byte* bytes = (const byte*)BufferMap(staging);
        captured = EncodeCopiedImage(bytes, regionWidth, regionHeight, format, fileFormat, outStream, outError);
    }
    else
    {
        outError = "waiting for the copy to finish failed";
    }

    DestroyFence(fence);
    DestroyCmdBuffer(cmdBuf);
    DestroyCmdBufferPool(pool);
    DestroyBuffer(staging);

    return captured;
}

//------------------------------------------------------------------------------
/**
*/
bool
DebugGetSwapchainInfo(const CoreGraphics::SwapchainId id, DebugSwapchainInfo& outInfo)
{
    if (CoreGraphics::InvalidSwapchainId == id)
        return false;

    outInfo.numImages = swapchainAllocator.Get<Swapchain_Images>(id.id).Size();
    outInfo.lastPresented = (IndexT)swapchainAllocator.Get<Swapchain_LastPresented>(id.id);
    const DisplayMode& displayMode = swapchainAllocator.Get<Swapchain_DisplayMode>(id.id);
    outInfo.width = displayMode.GetWidth();
    outInfo.height = displayMode.GetHeight();
    outInfo.format = VkFormatToPixelFormat(swapchainAllocator.Get<Swapchain_Format>(id.id));
    return true;
}

//------------------------------------------------------------------------------
/**
*/
bool
DebugCaptureSwapchainImage(const CoreGraphics::SwapchainId id, IndexT imageIndex, const Ptr<IO::Stream>& outStream, ImageFileFormat::Code fileFormat, Util::String& outError)
{
    DebugSwapchainInfo info;
    if (!DebugGetSwapchainInfo(id, info))
    {
        outError = "no swapchain";
        return false;
    }
    if (imageIndex < 0 || imageIndex >= info.numImages)
    {
        outError = "no such backbuffer index";
        return false;
    }
    if (PixelFormat::InvalidPixelFormat == info.format)
    {
        outError = "swapchain format can't be decoded for viewing";
        return false;
    }

    const Util::Array<VkImage>& images = swapchainAllocator.Get<Swapchain_Images>(id.id);
    const CoreGraphics::QueueType queueType = swapchainAllocator.Get<Swapchain_QueueType>(id.id);

    return CaptureVkImage(images[imageIndex], 0, info.format, queueType,
        VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, 0, 0, (IndexT)info.width, (IndexT)info.height, outStream, fileFormat, outError);
}

//------------------------------------------------------------------------------
/**
*/
bool
DebugCaptureScreenshot(const CoreGraphics::SwapchainId id, IndexT x, IndexT y, IndexT width, IndexT height, const Ptr<IO::Stream>& outStream, ImageFileFormat::Code fileFormat, Util::String& outError)
{
    DebugSwapchainInfo info;
    if (!DebugGetSwapchainInfo(id, info))
    {
        outError = "no swapchain";
        return false;
    }

    // a zero sized area means the whole backbuffer
    if (width <= 0 || height <= 0)
    {
        x = 0;
        y = 0;
        width = (IndexT)info.width;
        height = (IndexT)info.height;
    }

    // clamp so the copy always stays inside the image
    const IndexT maxX = Math::max((IndexT)0, (IndexT)info.width - 1);
    x = Math::clamp(x, (IndexT)0, maxX);
    width = Math::min(width, (IndexT)info.width - x);
    const IndexT maxY = Math::max((IndexT)0, (IndexT)info.height - 1);
    y = Math::clamp(y, (IndexT)0, maxY);
    height = Math::min(height, (IndexT)info.height - y);
    if (width <= 0 || height <= 0)
    {
        outError = "the requested area is outside the image";
        return false;
    }

    if (PixelFormat::InvalidPixelFormat == info.format)
    {
        outError = "swapchain format can't be decoded for viewing";
        return false;
    }

    const Util::Array<VkImage>& images = swapchainAllocator.Get<Swapchain_Images>(id.id);
    const CoreGraphics::QueueType queueType = swapchainAllocator.Get<Swapchain_QueueType>(id.id);
    const IndexT presented = (IndexT)swapchainAllocator.Get<Swapchain_LastPresented>(id.id);

    return CaptureVkImage(images[presented], 0, info.format, queueType,
        VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, x, y, width, height, outStream, fileFormat, outError);
}

//------------------------------------------------------------------------------
/**
*/
bool
DebugTextureCanShow(const CoreGraphics::TextureId id, const IndexT mip, Util::String& outReason)
{
    if (CoreGraphics::InvalidTextureId == id)
    {
        outReason = "no such texture";
        return false;
    }

    // a hand written id in the address bar can point at nothing, or at a slot of
    // a texture that is gone again, so the id is checked before anything reads it
    if ((uint32_t)id.id >= (uint32_t)textureAllocator.Size())
    {
        outReason = "no such texture";
        return false;
    }
#ifdef WITH_NEBULA_EDITOR
    if (InvalidIndex == TrackedTextures.FindIndex(id))
    {
        outReason = "no such texture";
        return false;
    }
#endif

    const PixelFormat::Code format = TextureGetPixelFormat(id);
    if (PixelFormat::IsDepthStencilFormat(format))
    {
        outReason = "depth and stencil images can't be copied out this way";
        return false;
    }
    if (PixelFormat::ToCompressed(format))
    {
        outReason.Format("compressed images (%s) can't be turned into a picture here", PixelFormat::ToString(format).AsCharPtr());
        return false;
    }
    if (0 == ViewableTexelSize(format))
    {
        outReason.Format("this pixel format can't be shown as a picture: %s", PixelFormat::ToString(format).AsCharPtr());
        return false;
    }
    if (TextureGetNumSamples(id) > 1)
    {
        outReason = "multisampled images can't be copied out directly";
        return false;
    }

    const SizeT mips = TextureGetNumMips(id);
    if (mip < 0 || (SizeT)mip >= mips)
    {
        outReason = "no such mip level";
        return false;
    }
    if (VK_NULL_HANDLE == TextureGetVkImage(id))
    {
        outReason = "texture has no image behind it";
        return false;
    }
    return true;
}

//------------------------------------------------------------------------------
/**
*/
bool
DebugCaptureTexture(const CoreGraphics::TextureId id, IndexT mip, const Ptr<IO::Stream>& outStream, ImageFileFormat::Code fileFormat, Util::String& outError)
{
    if (!DebugTextureCanShow(id, mip, outError))
        return false;

    const TextureDimensions dims = TextureGetDimensions(id);

    const IndexT mipWidth = Math::max(1, (IndexT)dims.width >> mip);
    const IndexT mipHeight = Math::max(1, (IndexT)dims.height >> mip);

    // an image created for sampling keeps the layout it was created with, so the
    // copy can start and end there instead of throwing the contents away
    const VkImageLayout layout = VkTypes::AsVkImageLayout(TextureGetDefaultLayout(id));

    return CaptureVkImage(TextureGetVkImage(id), mip, TextureGetPixelFormat(id), CoreGraphics::GraphicsQueueType,
        layout, 0, 0, mipWidth, mipHeight, outStream, fileFormat, outError);
}

} // namespace Vulkan
//------------------------------------------------------------------------------
