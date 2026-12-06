//------------------------------------------------------------------------------
//  histogramcontext.cc
//  (C) 2021 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------

#include "frame/framescript.h"
#include "graphics/graphicsserver.h"
#include "histogramcontext.h"
#include "frame/framesubgraph.h"
#include "frame/framecode.h"

#include "graphics/globalconstants.h"
#include "graphics/view.h"
#include "gpulang/render/system_shaders/histogram_cs.h"
#include "core/cvar.h"
#include "graphics/environmentcontext.h"

#include "frame/default.h"

namespace PostEffects
{

__ImplementPluginContext(PostEffects::HistogramContext);

struct ViewData
{
    CoreGraphics::BufferId buf;
    // One table per buffered frame, so a resize never rewrites a table a frame on the GPU still uses
    CoreGraphics::ResourceTableSet res;
};

struct
{
    CoreGraphics::ShaderId histogramShader;
    CoreGraphics::ShaderProgramId histogramCategorizeProgram;
    CoreGraphics::BufferId histogramCounters;
    CoreGraphics::ResourceTableId histogramTable;
    CoreGraphics::BufferId histogramConstants;
    CoreGraphics::BufferId histogramClearCountersBuffer;
    CoreGraphics::ResourceTableId histogramResourceTable;
    CoreGraphics::BufferSet histogramReadbackBuffers;

    Util::FixedArray<CoreGraphics::TextureViewId> downsampledColorBufferViews;

    Math::float2 offset, size;
    int mip;

    // Window as a fraction of the light buffer, offset and size above are in texels of the mip
    Math::float2 windowOffset = { 0.0f, 0.0f };
    Math::float2 windowSize = { 1.0f, 1.0f };

    float logLuminanceRange;
    Core::CVar* minLuminance;
    float logMinLuminance;

    float previousLum;


    Util::Dictionary<Graphics::ViewId, ViewData> viewHistogramBuffers;

} histogramState;

//------------------------------------------------------------------------------
/**
    Writes one of a view's tables, with the light buffer of the current size
*/
static void
WriteViewTable(const CoreGraphics::ResourceTableId table, const CoreGraphics::BufferId constants)
{
    CoreGraphics::ResourceTableSetRWBuffer(table, {
        histogramState.histogramCounters,
        HistogramCs::HistogramBuffer::BINDING,
        0,
        CoreGraphics::BufferGetByteSize(histogramState.histogramCounters),
        0
    });
    CoreGraphics::ResourceTableSetConstantBuffer(table, {
        constants,
        HistogramCs::HistogramConstants::BINDING
    });
    CoreGraphics::ResourceTableSetTexture(table,
    {
        FrameScript_default::Texture_LightBuffer(),
        HistogramCs::ColorSource::BINDING,
        0,
        CoreGraphics::InvalidSamplerId,
        false,
        false
    });
    CoreGraphics::ResourceTableCommitChanges(table);
}

//------------------------------------------------------------------------------
/**
*/
HistogramContext::HistogramContext()
{
}

//------------------------------------------------------------------------------
/**
*/
HistogramContext::~HistogramContext()
{
}

//------------------------------------------------------------------------------
/**
*/
void
HistogramContext::Create()
{
    __CreatePluginContext();
    __bundle.OnViewportResized = HistogramContext::Resize;
    __bundle.OnViewCreated = HistogramContext::OnViewCreated;

    histogramState.histogramShader = CoreGraphics::ShaderGet("shd:system_shaders/histogram_cs.gplb");


    histogramState.minLuminance = Core::CVarCreate(Core::CVar_Float, "r_min_luminance", "0.1", "Minimum luminance, used for auto exposure");
    
    histogramState.histogramCategorizeProgram = CoreGraphics::ShaderGetProgram(histogramState.histogramShader, CoreGraphics::ShaderFeatureMask("HistogramCategorize"));

    CoreGraphics::BufferCreateInfo bufInfo;
    bufInfo.elementSize = sizeof(HistogramCs::HistogramBuffer::STRUCT);
    bufInfo.size = 1;
    bufInfo.usageFlags = CoreGraphics::BufferUsage::ReadWrite | CoreGraphics::BufferUsage::TransferSource;
    bufInfo.mode = CoreGraphics::DeviceLocal;
    bufInfo.queueSupport = CoreGraphics::GraphicsQueueSupport;
    uint initDatas[256] = { 0 };
    bufInfo.data = initDatas;
    bufInfo.dataSize = sizeof(initDatas);
    histogramState.histogramCounters = CoreGraphics::CreateBuffer(bufInfo);

    // create clear buffer
    bufInfo.usageFlags = CoreGraphics::BufferUsage::TransferSource;
    histogramState.histogramClearCountersBuffer = CoreGraphics::CreateBuffer(bufInfo);

    // setup readback buffers
    bufInfo.mode = CoreGraphics::HostCached;
    bufInfo.data = nullptr;
    bufInfo.dataSize = 0;
    bufInfo.usageFlags = CoreGraphics::BufferUsage::TransferDestination;
    histogramState.histogramReadbackBuffers.Create(bufInfo);

    histogramState.histogramResourceTable = CoreGraphics::ShaderCreateResourceTable(histogramState.histogramShader, NEBULA_BATCH_GROUP);
    CoreGraphics::ResourceTableSetRWBuffer(histogramState.histogramResourceTable, {
        histogramState.histogramCounters,
        HistogramCs::HistogramBuffer::BINDING,
        0,
        CoreGraphics::BufferGetByteSize(histogramState.histogramCounters),
        0
    });
    CoreGraphics::ResourceTableCommitChanges(histogramState.histogramResourceTable);

    Graphics::GraphicsServer::Instance()->RegisterGraphicsContext(&__bundle, &__state);
}

//------------------------------------------------------------------------------
/**
*/
void
HistogramContext::Discard()
{
}

//------------------------------------------------------------------------------
/**
*/
void
HistogramContext::SetWindow(const Math::float2 offset, Math::float2 size, int mip)
{
    CoreGraphics::TextureId source = FrameScript_default::Texture_LightBuffer();
    auto dims = CoreGraphics::TextureGetDimensions(source);
    SizeT mippedWidth = dims.width >> mip;
    SizeT mippedHeight = dims.height >> mip;
    histogramState.offset = { mippedWidth * offset.x, mippedHeight * offset.y };
    histogramState.size = { mippedWidth * size.x, mippedHeight * size.y };
    histogramState.mip = mip;
    histogramState.windowOffset = offset;
    histogramState.windowSize = size;
}

//------------------------------------------------------------------------------
/**
*/
void
HistogramContext::Setup()
{
    CoreGraphics::TextureId source = FrameScript_default::Texture_LightBuffer();
    auto dims = CoreGraphics::TextureGetDimensions(source);
    CoreGraphics::ResourceTableSetTexture(histogramState.histogramResourceTable,
    {
            source,
            HistogramCs::ColorSource::BINDING,
            0,
            CoreGraphics::InvalidSamplerId,
            false,
            false
    });
    CoreGraphics::ResourceTableCommitChanges(histogramState.histogramResourceTable);

    histogramState.logLuminanceRange = Math::log2(65000.0f); // R11G11B10 maxes out around 65k (https://www.khronos.org/opengl/wiki/Small_Float_Formats)
    //histogramState.logMinLuminance = Math::log2(10.0f);

    histogramState.offset.x = 0;
    histogramState.offset.y = 0;
    histogramState.size.x = 1.0f;
    histogramState.size.y = 1.0f;

    FrameScript_default::Bind_HistogramCounters(histogramState.histogramCounters);
    FrameScript_default::RegisterSubgraph_HistogramBin_Compute([](const CoreGraphics::CmdBufferId cmdBuf, const CoreGraphics::QueueType queue, const Math::rectangle<int>& viewport, const IndexT frame, const IndexT bufferIndex)
    {
        HistogramCs::HistogramConstants::STRUCT constants;
        constants.Mip = histogramState.mip;
        constants.WindowOffset[0] = histogramState.offset.x;
        constants.WindowOffset[1] = histogramState.offset.y;
        constants.TextureSize[0] = histogramState.size.x;
        constants.TextureSize[1] = histogramState.size.y;
        constants.InvLogLuminanceRange = 1 / histogramState.logLuminanceRange;
        constants.MinLogLuminance = histogramState.logMinLuminance;
        CoreGraphics::CmdUpdateBuffer(cmdBuf, histogramState.histogramConstants, 0, sizeof(constants), &constants);

        CoreGraphics::CmdSetShaderProgram(cmdBuf, histogramState.histogramCategorizeProgram, queue, false);
        CoreGraphics::CmdSetResourceTable(cmdBuf, histogramState.histogramTable, NEBULA_BATCH_GROUP, CoreGraphics::ComputePipeline, nullptr);
        int groupsX = (histogramState.size.x - histogramState.offset.x) / 256;
        int groupsY = (histogramState.size.y - histogramState.offset.y);
        CoreGraphics::CmdDispatch(cmdBuf, groupsX, groupsY, 1);
    }, {
        { FrameScript_default::BufferIndex::HistogramCounters, CoreGraphics::PipelineStage::ComputeShaderWrite }
    }, {
        { FrameScript_default::TextureIndex::LightBuffer, CoreGraphics::PipelineStage::ComputeShaderRead }
    });

    FrameScript_default::RegisterSubgraph_HistogramCopy_Compute([](const CoreGraphics::CmdBufferId cmdBuf, const CoreGraphics::QueueType queue, const Math::rectangle<int>& viewport, const IndexT frame, const IndexT bufferIndex)
    {
        CoreGraphics::BarrierPush(
            cmdBuf,
            CoreGraphics::PipelineStage::HostRead,
            CoreGraphics::PipelineStage::TransferWrite,
            CoreGraphics::BarrierDomain::Global,
            {
                CoreGraphics::BufferBarrierInfo
                {
                histogramState.histogramReadbackBuffers.buffers[bufferIndex],
                CoreGraphics::BufferSubresourceInfo()
                },
            });

        CoreGraphics::BufferCopy from, to;
        from.offset = 0;
        to.offset = 0;
        CoreGraphics::CmdCopy(
            cmdBuf,
            histogramState.histogramCounters, { from },
            histogramState.histogramReadbackBuffers.buffers[bufferIndex], { to }, CoreGraphics::BufferGetByteSize(histogramState.histogramCounters));

        CoreGraphics::BarrierPop(cmdBuf);
    }, {
        { FrameScript_default::BufferIndex::HistogramCounters, CoreGraphics::PipelineStage::TransferRead }
    });

    FrameScript_default::RegisterSubgraph_HistogramClear_Compute([](const CoreGraphics::CmdBufferId cmdBuf, const CoreGraphics::QueueType queue, const Math::rectangle<int>& viewport, const IndexT frame, const IndexT bufferIndex)
    {
        // Clear histogram counters
        uint initDatas[255] = { 0 };
        CoreGraphics::BufferUpload(cmdBuf, histogramState.histogramCounters, initDatas, 255, 0);
    }, {
        { FrameScript_default::BufferIndex::HistogramCounters, CoreGraphics::PipelineStage::TransferWrite }
    });
}

//------------------------------------------------------------------------------
/**
*/
void
HistogramContext::UpdateViewResources(const Graphics::ViewId view, const Graphics::FrameContext& ctx)
{
    CoreGraphics::BufferInvalidate(histogramState.histogramReadbackBuffers.buffers[ctx.bufferIndex], 0, NEBULA_WHOLE_BUFFER_SIZE);
    int* buf = CoreGraphics::BufferMap<int>(histogramState.histogramReadbackBuffers.buffers[ctx.bufferIndex]);

    // Get per-view constants
    histogramState.histogramTable = histogramState.viewHistogramBuffers[view].res.Get(ctx.bufferIndex);
    histogramState.histogramConstants = histogramState.viewHistogramBuffers[view].buf;

     HistogramContext::UpdateConstants();

    int numPixels = histogramState.size.x * histogramState.size.y;
    int numBlackPixels = buf[0];
    int numInterestingPixels = Math::max(numPixels - numBlackPixels, 1);

    // sum up all buckets and use their index as a weight
    // meaning bucket 1 are low values, and bucket 255 are high values
    int totalLum = 0;
    for (int i = 1; i < 255; i++)
    {
        totalLum += i * buf[i];
    }

    // we only want to divide by the pixels which are non-black
    float averageLum = (totalLum / float(numInterestingPixels)) - 1.0f;

    // convert from log space back to luminance
    averageLum = Math::exp2(((averageLum / 254.0f) * histogramState.logLuminanceRange) + histogramState.logMinLuminance);

    Timing::Time time = FrameSync::FrameSyncTimer::Instance()->GetFrameTime();
    float lum = histogramState.previousLum + (averageLum - histogramState.previousLum) * time;
    histogramState.previousLum = lum;

    // The adaptation keeps running under a fixed exposure, so it starts from the scene when the exposure is let go.
    // The tone mapping divides by 9.6 times the average and the maximum luminance, a fixed exposure is the average
    // that makes that division a multiplication by it
    const float exposure = Graphics::EnvironmentContext::GetExposure();
    if (exposure > 0.0f)
    {
        lum = 1.0f / (9.6f * exposure * Math::max(0.01f, Graphics::EnvironmentContext::GetMaxLuminance()));
    }

    Shared::ViewConstants::STRUCT& constants = ViewGetViewConstants(view);
    constants.Time_Random_Luminance_X[2] = lum;
}

//------------------------------------------------------------------------------
/**
*/
void
HistogramContext::UpdateConstants()
{
    float minLuminance = Core::CVarReadFloat(histogramState.minLuminance);
    Core::CVarSetModified(histogramState.minLuminance, false);

    histogramState.logMinLuminance = Math::log2(minLuminance);
}

//------------------------------------------------------------------------------
/**
*/
void
HistogramContext::Resize(const uint framescriptHash, SizeT width, SizeT height)
{
    if (framescriptHash == FrameScript_default::ID)
    {
        CoreGraphics::TextureId source = FrameScript_default::Texture_LightBuffer();
        CoreGraphics::ResourceTableSetTexture(
            histogramState.histogramResourceTable,
            {source, HistogramCs::ColorSource::BINDING, 0, CoreGraphics::InvalidSamplerId, false, false}
        );
        CoreGraphics::ResourceTableCommitChanges(histogramState.histogramResourceTable);

        // The dispatch binds the per view tables. Frames still on the GPU keep theirs, which point to the old
        // light buffer until it is deleted. This frame's table is written now, before the frame is submitted,
        // the others when their frames come around
        for (IndexT i = 0; i < histogramState.viewHistogramBuffers.Size(); i++)
        {
            CoreGraphics::ResourceTableSet& tables = histogramState.viewHistogramBuffers.ValueAtIndex(i).res;
            tables.Invalidate();
            tables.Get(CoreGraphics::GetBufferedFrameIndex());
        }

        // The window is in texels, recompute it for the new size
        SetWindow(histogramState.windowOffset, histogramState.windowSize, histogramState.mip);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
HistogramContext::OnViewCreated(const Graphics::ViewId view)
{
    CoreGraphics::BufferCreateInfo bufInfo;
    bufInfo.elementSize = sizeof(HistogramCs::HistogramConstants::STRUCT);
    bufInfo.mode = CoreGraphics::DeviceAndHost;
    bufInfo.usageFlags = CoreGraphics::BufferUsage::ConstantBuffer | CoreGraphics::BufferUsage::TransferDestination;
    bufInfo.data = nullptr;
    bufInfo.dataSize = 0;
    CoreGraphics::BufferId buf = CoreGraphics::CreateBuffer(bufInfo);

    // Each table is written when its frame is first recorded
    CoreGraphics::ResourceTableSet res = CoreGraphics::ShaderCreateResourceTableSet(histogramState.histogramShader, NEBULA_BATCH_GROUP);
    res.SetUpdate([buf](const CoreGraphics::ResourceTableId table) { WriteViewTable(table, buf); });
    res.Invalidate();

    histogramState.viewHistogramBuffers.Add(view, { buf, res });
}

//------------------------------------------------------------------------------
/**
*/
void
HistogramContext::OnViewRemoved(const Graphics::ViewId view)
{
    IndexT viewIndex = histogramState.viewHistogramBuffers.FindIndex(view);
    n_assert(viewIndex != InvalidIndex);
    CoreGraphics::DestroyBuffer(histogramState.viewHistogramBuffers.ValueAtIndex(viewIndex).buf);
    histogramState.viewHistogramBuffers.ValueAtIndex(viewIndex).res.Destroy();
    histogramState.viewHistogramBuffers.EraseAtIndex(viewIndex);
}

} // namespace PostEffects
