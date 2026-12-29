//------------------------------------------------------------------------------
//  texture.cc
//  (C) 2007 Radon Labs GmbH
//  (C) 2013-2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------

#include "coregraphics/config.h"
#include "coregraphics/texture.h"
#include "coregraphics/displaydevice.h"

namespace CoreGraphics
{

TextureId White1D;
TextureId Black2D;
TextureId White2D;
TextureId WhiteCube;
TextureId White3D;
TextureId White1DArray;
TextureId White2DArray;
TextureId WhiteCubeArray;
TextureId Red2D;
TextureId Green2D;
TextureId Blue2D;
TextureId FlatNormal2D;
TextureId DefaultMaterial2D;

#ifdef WITH_NEBULA_EDITOR
Util::Array<CoreGraphics::TextureId> TrackedTextures;
#endif
//------------------------------------------------------------------------------
/**
*/
void
TextureGenerateMipmaps(const CoreGraphics::CmdBufferId cmdBuf, const TextureId id)
{
    N_CMD_SCOPE(cmdBuf, NEBULA_MARKER_TRANSFER, "Mipmap");
    SizeT numMips = CoreGraphics::TextureGetNumMips(id);

    // calculate number of mips
    TextureDimensions dims = TextureGetDimensions(id);

    IndexT mip;
    for (mip = 0; mip < numMips - 1; mip++)
    {
        TextureDimensions biggerDims = dims;
        dims.width = dims.width >> 1;
        dims.height = dims.height >> 1;

        Math::rectangle<SizeT> fromRegion;
        fromRegion.left = 0;
        fromRegion.top = 0;
        fromRegion.right = biggerDims.width;
        fromRegion.bottom = biggerDims.height;

        Math::rectangle<SizeT> toRegion;
        toRegion.left = 0;
        toRegion.top = 0;
        toRegion.right = dims.width;
        toRegion.bottom = dims.height;

        // Transition source to source
        CoreGraphics::CmdBarrier(
            cmdBuf,
            CoreGraphics::PipelineStage::AllShadersRead,
            CoreGraphics::PipelineStage::TransferRead,
            CoreGraphics::BarrierDomain::Global,
            {
                {
                    id,
                    CoreGraphics::TextureSubresourceInfo{ CoreGraphics::ImageBits::ColorBits, (uint)mip, 1, 0, 1 },
                }
            });

        CoreGraphics::CmdBarrier(
            cmdBuf,
            CoreGraphics::PipelineStage::AllShadersRead,
            CoreGraphics::PipelineStage::TransferWrite,
            CoreGraphics::BarrierDomain::Global,
            {
                {
                    id,
                    CoreGraphics::TextureSubresourceInfo{ CoreGraphics::ImageBits::ColorBits, (uint)mip + 1, 1, 0, 1 },
                }
            });
        CoreGraphics::TextureCopy from{ .region = fromRegion, .mip = (uint)mip, .layer = 0, .bits = CoreGraphics::ImageBits::ColorBits };
        CoreGraphics::TextureCopy to{ .region = toRegion, .mip = (uint)mip + 1, .layer = 0, .bits = CoreGraphics::ImageBits::ColorBits };
        CoreGraphics::CmdBlit(cmdBuf, id, from, id, to);

        CoreGraphics::CmdBarrier(
            cmdBuf,
            CoreGraphics::PipelineStage::TransferWrite,
            CoreGraphics::PipelineStage::AllShadersRead,
            CoreGraphics::BarrierDomain::Global,
            {
                {
                    id,
                    CoreGraphics::TextureSubresourceInfo{ CoreGraphics::ImageBits::ColorBits, (uint)mip + 1, 1, 0, 1 },
                }
            });

        // Transition source to source
        CoreGraphics::CmdBarrier(
            cmdBuf,
            CoreGraphics::PipelineStage::TransferRead,
            CoreGraphics::PipelineStage::AllShadersRead,
            CoreGraphics::BarrierDomain::Global,
            {
                {
                    id,
                    CoreGraphics::TextureSubresourceInfo{ CoreGraphics::ImageBits::ColorBits, (uint)mip, 1, 0, 1 },
                }
            });
    }
}

//------------------------------------------------------------------------------
/**
    The upload memory is shared with the streaming threads, which fill it while a level loads. An upload that doesn't fit
    gets a buffer of its own, streaming can try again later but here the data is only around for this call
*/
void
TextureUpdate(const CoreGraphics::CmdBufferId cmd, CoreGraphics::TextureId tex, const SizeT width, SizeT height, SizeT mip, SizeT layer, const void* data, SizeT dataSize)
{
    // Only allow this on the main thread
    n_assert(Threading::Thread::GetMyThreadId() == Threading::MainThreadId);

    CoreGraphics::PixelFormat::Code fmt = TextureGetPixelFormat(tex);
    uint blockSize = CoreGraphics::PixelFormat::ToBlockSize(fmt);
    SizeT alignment = CoreGraphics::PixelFormat::ToTexelSize(fmt) / blockSize;
    auto [alloc, buffer] = CoreGraphics::UploadArray(data, dataSize, alignment);
    const bool ownBuffer = buffer == CoreGraphics::InvalidBufferId;
    if (ownBuffer)
    {
        CoreGraphics::BufferCreateInfo bufInfo;
        bufInfo.name = "Texture Staging Buffer";
        bufInfo.byteSize = dataSize;
        bufInfo.usageFlags = CoreGraphics::BufferUsage::TransferSource;
        bufInfo.mode = CoreGraphics::BufferAccessMode::HostLocal;
        bufInfo.queueSupport = CoreGraphics::GraphicsQueueSupport;
        bufInfo.data = data;
        bufInfo.dataSize = dataSize;
        buffer = CoreGraphics::CreateBuffer(bufInfo);
    }

    // Then run a copy on the command buffer
    CoreGraphics::BufferCopy bufCopy;
    bufCopy.offset = ownBuffer ? 0 : alloc.offset;
    bufCopy.imageHeight = 0;
    bufCopy.rowLength = 0;
    CoreGraphics::TextureCopy texCopy;
    texCopy.layer = layer;
    texCopy.mip = mip;
    texCopy.region.set(0, 0, width, height);
    CoreGraphics::CmdCopy(cmd, buffer, {bufCopy}, tex, {texCopy});

    // Both are let go when the frame is done
    if (ownBuffer)
    {
        CoreGraphics::DestroyBuffer(buffer);
    }
    else
    {
        CoreGraphics::EnqueueUploadsFlushAndFree({ alloc });
    }
}

//------------------------------------------------------------------------------
/**
*/
TextureCreateInfoAdjusted
TextureGetAdjustedInfo(const TextureCreateInfo& info)
{
    TextureCreateInfoAdjusted rt;

    n_assert(info.width > 0 && info.height > 0 && info.depth > 0);
    if (info.type == CoreGraphics::TextureCubeArray || info.type == CoreGraphics::TextureCube)
        n_assert(info.layers == 6);
    rt.name = info.name;
    rt.usage = info.usage;
    rt.data = info.data;
	rt.dataSize = info.dataSize;
    rt.type = info.type;
    rt.format = info.format;
    rt.width = (SizeT)info.width;
    rt.height = (SizeT)info.height;
    rt.depth = (SizeT)info.depth;
    rt.widthScale = 0;
    rt.heightScale = 0;
    rt.depthScale = 0;
    rt.mips = info.mips;
    rt.minMip = info.minMip;
    rt.layers = info.layers;
    rt.clear = info.clear;
    rt.clearColorF4 = info.clearColorF4;
    rt.samples = info.samples;
    rt.bindless = info.bindless;
    rt.sparse = info.sparse;
    rt.window = CoreGraphics::InvalidWindowId;
    rt.alias = info.alias;
    rt.defaultLayout = info.defaultLayout;
    rt.swizzle = info.swizzle;

    // correct depth-stencil formats if layout is shader read
    if (CoreGraphics::PixelFormat::IsDepthFormat(rt.format) && rt.defaultLayout == CoreGraphics::ImageLayout::ShaderRead)
        rt.defaultLayout = CoreGraphics::ImageLayout::DepthStencilRead;

    // if the mip value is set to auto generate mips, generate mip chain
    if (info.mips == TextureAutoMips)
    {
        // calculate the second logarithm of height and width and pick the smallest value to guarantee no 0xN or Nx0 sizes
        // add 1 because we always have one mip
        rt.mips = Math::min(Math::log2(rt.width), Math::log2(rt.height)) + 1;
    }
    return rt;
}


#ifdef WITH_NEBULA_EDITOR
//------------------------------------------------------------------------------
/**
*/
const Util::Array<CoreGraphics::TextureId>&
TextureGetCreated()
{
    return TrackedTextures;
}
#endif


} // namespace CoreGraphics
