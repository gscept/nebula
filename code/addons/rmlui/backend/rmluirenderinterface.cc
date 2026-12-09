//------------------------------------------------------------------------------
//  backend/rmluirenderinterface.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "render/stdneb.h"
#include "rmluirenderinterface.h"
#include "coregraphics/shader.h"
#include "coregraphics/graphicsdevice.h"
#include "coregraphics/barrier.h"
#include "resources/resourceserver.h"
#include "io/ioserver.h"
#include "io/stream.h"
#include "io/path.h"
#include "stb_image.h"

#include "gpulang/rmlui/rmlui.h"

#include <RmlUi/Core/Vertex.h>
#include <RmlUi/Core/DecorationTypes.h>
#include <RmlUi/Core/Dictionary.h>
#include <RmlUi/Core/Log.h>
#include <RmlUi/Core/Math.h>
#include <RmlUi/Core/Variant.h>

namespace RmlUi
{

static_assert(sizeof(Rml::Vertex) == 20, "RmlUi vertex layout changed, update the vertex layout");

namespace
{

constexpr SizeT MaxDrawsPerFrame = 2048;
constexpr int MaxNumStops = 16;
constexpr int BlurNumWeights = 4;
constexpr uint FlagLinearTexture = 1u;

const char* ProgramMasks[] =
{
    "Draw", "DrawClip", "Gradient", "GradientClip", "ClipReplace", "ClipIncrement",
    "CopyReplace", "CopyBlend", "CopyBlendClip", "ColorMatrix", "BlendMask", "Blur", "DropShadow"
};

enum GradientFunction : uint
{
    Gradient_Linear,
    Gradient_Radial,
    Gradient_Conic,
    Gradient_RepeatingLinear,
    Gradient_RepeatingRadial,
    Gradient_RepeatingConic
};

enum class FilterType { Invalid, Passthrough, Blur, DropShadow, ColorMatrix, MaskImage };

struct CompiledFilter
{
    FilterType type = FilterType::Invalid;
    float blendFactor = 1.0f;
    float sigma = 0.0f;
    Rml::Vector2f offset;
    Rml::ColourbPremultiplied color;
    Rml::Matrix4f colorMatrix;
};

struct CompiledShader
{
    Rmlui::RmlUiDraw draw;
};

//------------------------------------------------------------------------------
/**
*/
Rml::Colourf
ToColorf(Rml::ColourbPremultiplied c)
{
    Rml::Colourf result;
    for (int i = 0; i < 4; i++)
    {
        result[i] = (1.0f / 255.0f) * float(c[i]);
    }
    return result;
}

//------------------------------------------------------------------------------
/**
    Offset by half texels so lookups clamp to fragment centers and don't bleed
*/
void
SetTexCoordLimits(Rmlui::RmlUiDraw& draw, Rml::Rectanglei rect, SizeT width, SizeT height)
{
    draw.TexCoordMin[0] = (float(rect.Left()) + 0.5f) / float(width);
    draw.TexCoordMin[1] = (float(rect.Top()) + 0.5f) / float(height);
    draw.TexCoordMax[0] = (float(rect.Right()) - 0.5f) / float(width);
    draw.TexCoordMax[1] = (float(rect.Bottom()) - 0.5f) / float(height);
}

//------------------------------------------------------------------------------
/**
*/
Rmlui::RmlUiDraw
EmptyDraw()
{
    Rmlui::RmlUiDraw draw;
    Memory::Clear(&draw, sizeof(draw));
    draw.Factor = 1.0f;
    return draw;
}

//------------------------------------------------------------------------------
/**
    Quad in clip space. uv (0,0) is the top left of the target, like UI space,
    so nothing needs flipping
*/
void
FullscreenQuad(Rml::Vertex (&vertices)[4], Rml::Vector2f uvOffset, Rml::Vector2f uvScale)
{
    const Rml::Vector2f positions[] = { { -1.0f, -1.0f }, { 1.0f, -1.0f }, { 1.0f, 1.0f }, { -1.0f, 1.0f } };
    const Rml::Vector2f uvs[] = { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f } };
    for (int i = 0; i < 4; i++)
    {
        vertices[i].position = positions[i];
        vertices[i].colour = Rml::ColourbPremultiplied(255, 255, 255, 255);
        vertices[i].tex_coord = uvs[i] * uvScale + uvOffset;
    }
}
const int FullscreenIndices[] = { 0, 1, 2, 0, 2, 3 };

} // namespace

//------------------------------------------------------------------------------
/**
*/
RmlUiRenderInterface::RmlUiRenderInterface()
    : shader(CoreGraphics::InvalidShaderId)
    , presentProgram(CoreGraphics::InvalidShaderProgramId)
    , presentPipeline(CoreGraphics::InvalidPipelineId)
    , vertexLayout(CoreGraphics::InvalidVertexLayoutId)
    , width(0)
    , height(0)
    , stencil(CoreGraphics::InvalidTextureId)
    , stencilStage(CoreGraphics::PipelineStage::DepthStencilRead)
    , numLayers(0)
    , cmdBuf(CoreGraphics::InvalidCmdBufferId)
    , bufferIndex(0)
    , vertexOffset(0)
    , indexOffset(0)
    , drawCount(0)
    , frameActive(false)
    , activeTarget(nullptr)
    , activeProgram(Program_NumPrograms)
    , scissorEnabled(false)
    , clipMaskEnabled(false)
    , stencilTestValue(0)
    , presentVertexOffset(0)
    , presentIndexOffset(0)
    , presentReady(false)
{
    for (auto& program : this->programs)
    {
        program = CoreGraphics::InvalidShaderProgramId;
    }
}

//------------------------------------------------------------------------------
/**
*/
RmlUiRenderInterface::~RmlUiRenderInterface()
{
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::Setup()
{
    static_assert(sizeof(ProgramMasks) / sizeof(ProgramMasks[0]) == Program_NumPrograms);

    this->shader = CoreGraphics::ShaderGet("shd:rmlui.gplb");
    for (int i = 0; i < Program_NumPrograms; i++)
    {
        this->programs[i] = CoreGraphics::ShaderGetProgram(this->shader, CoreGraphics::ShaderFeatureMask(ProgramMasks[i]));
    }
    this->presentProgram = CoreGraphics::ShaderGetProgram(this->shader, CoreGraphics::ShaderFeatureMask("Present"));

    // matches Rml::Vertex: position, premultiplied color, uv
    Util::Array<CoreGraphics::VertexComponent> components;
    components.Append(CoreGraphics::VertexComponent(0, CoreGraphics::VertexComponent::Float2, 0));
    components.Append(CoreGraphics::VertexComponent(1, CoreGraphics::VertexComponent::UByte4N, 0));
    components.Append(CoreGraphics::VertexComponent(2, CoreGraphics::VertexComponent::Float2, 0));
    this->vertexLayout = CoreGraphics::CreateVertexLayout({ .name = "RmlUi Vertex Layout", .comps = components });
    n_assert(CoreGraphics::VertexLayoutGetSize(this->vertexLayout) == sizeof(Rml::Vertex));

    this->frames.Resize(CoreGraphics::GetNumBufferedFrames());
    for (FrameBuffers& frame : this->frames)
    {
        frame.vertexCapacity = 4096;
        frame.indexCapacity = 8192;
        frame.vbo = this->CreateStreamBuffer("RmlUi VBO", CoreGraphics::BufferUsage::Vertex, sizeof(Rml::Vertex), frame.vertexCapacity, frame.vertexPtr);
        frame.ibo = this->CreateStreamBuffer("RmlUi IBO", CoreGraphics::BufferUsage::Index, sizeof(int), frame.indexCapacity, frame.indexPtr);
        byte* drawPtr = nullptr;
        frame.draws = this->CreateStreamBuffer("RmlUi Draws", CoreGraphics::BufferUsage::ReadWrite, sizeof(Rmlui::RmlUiDraw), MaxDrawsPerFrame, drawPtr);
        frame.drawPtr = (Rmlui::RmlUiDraw*)drawPtr;

        frame.table = CoreGraphics::ShaderCreateResourceTable(this->shader, NEBULA_BATCH_GROUP);
        CoreGraphics::ResourceTableSetRWBuffer(frame.table, { frame.draws, Rmlui::RmlUiDraws::BINDING, 0, NEBULA_WHOLE_BUFFER_SIZE, 0 });
        CoreGraphics::ResourceTableCommitChanges(frame.table);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::Discard()
{
    this->DestroyTargets();
    for (IndexT i = 0; i < this->images.Size(); i++)
    {
        Image* image = this->images.ValueAtIndex(i);
        CoreGraphics::DestroyTexture(image->texture);
        delete image;
    }
    this->images.Clear();
    for (FrameBuffers& frame : this->frames)
    {
        CoreGraphics::BufferUnmap(frame.vbo);
        CoreGraphics::DestroyBuffer(frame.vbo);
        CoreGraphics::BufferUnmap(frame.ibo);
        CoreGraphics::DestroyBuffer(frame.ibo);
        CoreGraphics::BufferUnmap(frame.draws);
        CoreGraphics::DestroyBuffer(frame.draws);
        CoreGraphics::DestroyResourceTable(frame.table);
    }
    this->frames.Clear();

    if (this->presentPipeline != CoreGraphics::InvalidPipelineId)
    {
        CoreGraphics::DestroyGraphicsPipeline(this->presentPipeline);
        this->presentPipeline = CoreGraphics::InvalidPipelineId;
    }
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::CreatePresentPipeline(const CoreGraphics::RenderPassId pass)
{
    if (this->presentPipeline != CoreGraphics::InvalidPipelineId)
    {
        CoreGraphics::DestroyGraphicsPipeline(this->presentPipeline);
    }
    CoreGraphics::InputAssemblyKey inputAssembly{ CoreGraphics::PrimitiveTopology::TriangleList, false };
    this->presentPipeline = CoreGraphics::CreateGraphicsPipeline({ this->presentProgram, CoreGraphics::InvalidPassId, 0, pass, inputAssembly });
}

//------------------------------------------------------------------------------
/**
*/
CoreGraphics::BufferId
RmlUiRenderInterface::CreateStreamBuffer(const char* name, CoreGraphics::BufferUsage usage, SizeT elementSize, SizeT numElements, byte*& outPtr)
{
    CoreGraphics::BufferCreateInfo info;
    info.name = name;
    info.size = numElements;
    info.elementSize = elementSize;
    info.mode = CoreGraphics::HostCached;
    info.usageFlags = usage;
    CoreGraphics::BufferId buf = CoreGraphics::CreateBuffer(info);
    outPtr = (byte*)CoreGraphics::BufferMap(buf);
    return buf;
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::CreateTarget(RenderTarget& target, const char* name)
{
    CoreGraphics::TextureCreateInfo texInfo;
    texInfo.name = name;
    texInfo.tag = "rmlui"_atm;
    texInfo.width = this->width;
    texInfo.height = this->height;
    texInfo.format = CoreGraphics::PixelFormat::R8G8B8A8;
    texInfo.usage = CoreGraphics::TextureUsage::Render | CoreGraphics::TextureUsage::TransferSource | CoreGraphics::TextureUsage::TransferDestination;
    target.texture = CoreGraphics::CreateTexture(texInfo);
    target.stage = CoreGraphics::PipelineStage::AllShadersRead;

    CoreGraphics::TextureViewCreateInfo viewInfo;
    viewInfo.name = name;
    viewInfo.tex = target.texture;
    viewInfo.format = CoreGraphics::PixelFormat::R8G8B8A8;
    viewInfo.bits = CoreGraphics::ImageBits::ColorBits;
    target.view = CoreGraphics::CreateTextureView(viewInfo);

    CoreGraphics::Subpass subpass;
    subpass.attachments.Append(0);
    subpass.depth = 1;
    subpass.numViewports = 1;
    subpass.numScissors = 1;

    const CoreGraphics::AttachmentFlagBits stencilFlags =
        CoreGraphics::AttachmentFlagBits::Load | CoreGraphics::AttachmentFlagBits::Store
        | CoreGraphics::AttachmentFlagBits::LoadStencil | CoreGraphics::AttachmentFlagBits::StoreStencil;

    // a pass destroys the views it is given (DestroyPass), so each pass gets views of its own; target.view is the
    // one the shaders sample
    CoreGraphics::TextureViewCreateInfo stencilViewInfo;
    stencilViewInfo.name = "RmlUi Stencil";
    stencilViewInfo.tex = this->stencil;
    stencilViewInfo.format = CoreGraphics::PixelFormat::D32S8;
    stencilViewInfo.bits = CoreGraphics::ImageBits::DepthBits | CoreGraphics::ImageBits::StencilBits;

    for (int clear = 0; clear < 2; clear++)
    {
        CoreGraphics::PassCreateInfo passInfo;
        passInfo.name = name;
        passInfo.attachments.Append(CoreGraphics::CreateTextureView(viewInfo));
        passInfo.attachmentFlags.Append((clear ? CoreGraphics::AttachmentFlagBits::Clear : CoreGraphics::AttachmentFlagBits::Load) | CoreGraphics::AttachmentFlagBits::Store);
        passInfo.attachmentClears.Append(Math::vec4(0.0f));
        passInfo.attachmentDepthStencil.Append(false);
        passInfo.attachments.Append(CoreGraphics::CreateTextureView(stencilViewInfo));
        passInfo.attachmentFlags.Append(stencilFlags);
        passInfo.attachmentClears.Append(Math::vec4(0.0f));
        passInfo.attachmentDepthStencil.Append(true);
        passInfo.subpasses.Append(subpass);
        (clear ? target.clearPass : target.loadPass) = CoreGraphics::CreatePass(passInfo);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::DestroyTarget(RenderTarget& target)
{
    if (target.texture == CoreGraphics::InvalidTextureId)
    {
        return;
    }
    CoreGraphics::DestroyPass(target.clearPass);
    CoreGraphics::DestroyPass(target.loadPass);
    CoreGraphics::DestroyTextureView(target.view);
    CoreGraphics::DestroyTexture(target.texture);
    target = RenderTarget();
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::DestroyTargets()
{
    for (RenderTarget* layer : this->layers)
    {
        this->DestroyTarget(*layer);
        delete layer;
    }
    this->layers.Clear();
    for (RenderTarget& target : this->postprocess)
    {
        this->DestroyTarget(target);
    }
    if (this->stencil != CoreGraphics::InvalidTextureId)
    {
        CoreGraphics::DestroyTexture(this->stencil);
        this->stencil = CoreGraphics::InvalidTextureId;
    }
    this->width = 0;
    this->height = 0;
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::EndActivePass()
{
    if (this->activeTarget != nullptr)
    {
        CoreGraphics::CmdEndPass(this->cmdBuf);
        this->activeTarget = nullptr;
        this->activeProgram = Program_NumPrograms;
    }
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::Transition(RenderTarget& target, CoreGraphics::PipelineStage stage)
{
    if (target.stage == stage)
    {
        return;
    }
    this->EndActivePass();
    CoreGraphics::CmdBarrier(this->cmdBuf, target.stage, stage, CoreGraphics::BarrierDomain::Global,
    {
        CoreGraphics::TextureBarrierInfo{ target.texture, CoreGraphics::TextureSubresourceInfo::Texture(CoreGraphics::ImageBits::ColorBits) }
    });
    target.stage = stage;
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::BindTarget(RenderTarget& target, bool clear)
{
    if (this->activeTarget == &target && !clear)
    {
        return;
    }
    this->EndActivePass();
    this->Transition(target, CoreGraphics::PipelineStage::ColorWrite);
    if (this->stencilStage != CoreGraphics::PipelineStage::DepthStencilWrite)
    {
        CoreGraphics::CmdBarrier(this->cmdBuf, this->stencilStage, CoreGraphics::PipelineStage::DepthStencilWrite, CoreGraphics::BarrierDomain::Global,
        {
            CoreGraphics::TextureBarrierInfo{ this->stencil, CoreGraphics::TextureSubresourceInfo::Texture(CoreGraphics::ImageBits::DepthBits | CoreGraphics::ImageBits::StencilBits) }
        });
        this->stencilStage = CoreGraphics::PipelineStage::DepthStencilWrite;
    }

    CoreGraphics::CmdBeginPass(this->cmdBuf, clear ? target.clearPass : target.loadPass);
    this->activeTarget = &target;
    this->activeProgram = Program_NumPrograms;

    const FrameBuffers& frame = this->frames[this->bufferIndex];
    CoreGraphics::CmdSetVertexLayout(this->cmdBuf, this->vertexLayout);
    CoreGraphics::CmdSetPrimitiveTopology(this->cmdBuf, CoreGraphics::PrimitiveTopology::TriangleList);
    CoreGraphics::CmdSetVertexBuffer(this->cmdBuf, 0, frame.vbo, 0);
    CoreGraphics::CmdSetIndexBuffer(this->cmdBuf, CoreGraphics::IndexType::Index32, frame.ibo, 0);
    CoreGraphics::CmdSetViewport(this->cmdBuf, Math::rectangle<int>(0, 0, this->width, this->height), 0);
    CoreGraphics::CmdSetStencilWriteMask(this->cmdBuf, 0xFF);
    CoreGraphics::CmdSetStencilReadMask(this->cmdBuf, 0xFF);
    this->ApplyScissor();
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::EnsureTopLayer()
{
    n_assert(this->numLayers > 0);
    this->BindTarget(*this->layers[this->numLayers - 1], false);
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::CopyTarget(RenderTarget& from, RenderTarget& to)
{
    this->EndActivePass();
    this->Transition(from, CoreGraphics::PipelineStage::TransferRead);
    this->Transition(to, CoreGraphics::PipelineStage::TransferWrite);
    const Math::rectangle<SizeT> region(0, 0, this->width, this->height);
    CoreGraphics::CmdCopy(this->cmdBuf, from.texture, { CoreGraphics::TextureCopy{ .region = region } }, to.texture, { CoreGraphics::TextureCopy{ .region = region } });
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::ApplyScissor()
{
    if (this->activeTarget == nullptr)
    {
        return;
    }
    const Rml::Rectanglei rect = this->GetScissorOrTarget();
    CoreGraphics::CmdSetScissorRect(this->cmdBuf, Math::rectangle<int>(rect.Left(), rect.Top(), rect.Right(), rect.Bottom()), 0);
}

//------------------------------------------------------------------------------
/**
*/
Rml::Rectanglei
RmlUiRenderInterface::GetScissorOrTarget() const
{
    const Rml::Rectanglei full = Rml::Rectanglei::FromSize(Rml::Vector2i(this->width, this->height));
    if (!this->scissorEnabled)
    {
        return full;
    }
    n_assert(this->scissor.Valid());
    return this->scissor.Intersect(full);
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::SetStencil(uint reference)
{
    CoreGraphics::CmdSetStencilRef(this->cmdBuf, reference, reference);
}

//------------------------------------------------------------------------------
/**
*/
uint
RmlUiRenderInterface::AllocDraw(const Rmlui::RmlUiDraw& draw)
{
    n_assert2(this->drawCount < MaxDrawsPerFrame, "RmlUi: too many effect draws in a frame, raise MaxDrawsPerFrame");
    this->frames[this->bufferIndex].drawPtr[this->drawCount] = draw;
    return (uint)this->drawCount++;
}

//------------------------------------------------------------------------------
/**
    Grows the buffers of the current frame. Draws already recorded keep reading
    from the old buffers, buffer destruction is delayed until the GPU is done.
*/
void
RmlUiRenderInterface::EnsureCapacity(SizeT numVertices, SizeT numIndices)
{
    FrameBuffers& frame = this->frames[this->bufferIndex];
    bool rebind = false;
    if (this->vertexOffset + numVertices > frame.vertexCapacity)
    {
        CoreGraphics::BufferFlush(frame.vbo, 0, this->vertexOffset * sizeof(Rml::Vertex));
        CoreGraphics::BufferUnmap(frame.vbo);
        CoreGraphics::DestroyBuffer(frame.vbo);
        frame.vertexCapacity = Math::max(frame.vertexCapacity * 2, numVertices * 2);
        frame.vbo = this->CreateStreamBuffer("RmlUi VBO", CoreGraphics::BufferUsage::Vertex, sizeof(Rml::Vertex), frame.vertexCapacity, frame.vertexPtr);
        this->vertexOffset = 0;
        rebind = true;
    }
    if (this->indexOffset + numIndices > frame.indexCapacity)
    {
        CoreGraphics::BufferFlush(frame.ibo, 0, this->indexOffset * sizeof(int));
        CoreGraphics::BufferUnmap(frame.ibo);
        CoreGraphics::DestroyBuffer(frame.ibo);
        frame.indexCapacity = Math::max(frame.indexCapacity * 2, numIndices * 2);
        frame.ibo = this->CreateStreamBuffer("RmlUi IBO", CoreGraphics::BufferUsage::Index, sizeof(int), frame.indexCapacity, frame.indexPtr);
        this->indexOffset = 0;
        rebind = true;
    }
    if (rebind && this->activeTarget != nullptr)
    {
        CoreGraphics::CmdSetVertexBuffer(this->cmdBuf, 0, frame.vbo, 0);
        CoreGraphics::CmdSetIndexBuffer(this->cmdBuf, CoreGraphics::IndexType::Index32, frame.ibo, 0);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::Draw(const Rml::Vertex* vertices, SizeT numVertices, const int* indices, SizeT numIndices, Rml::Vector2f translation, const DrawParams& params)
{
    n_assert(this->activeTarget != nullptr);
    if (numIndices == 0)
    {
        return;
    }

    this->EnsureCapacity(numVertices, numIndices);
    FrameBuffers& frame = this->frames[this->bufferIndex];
    Memory::Copy(vertices, frame.vertexPtr + this->vertexOffset * sizeof(Rml::Vertex), numVertices * sizeof(Rml::Vertex));
    Memory::Copy(indices, frame.indexPtr + this->indexOffset * sizeof(int), numIndices * sizeof(int));

    if (this->activeProgram != params.program)
    {
        CoreGraphics::CmdSetShaderProgram(this->cmdBuf, this->programs[params.program], CoreGraphics::GraphicsQueueType);
        CoreGraphics::CmdSetResourceTable(this->cmdBuf, this->frames[this->bufferIndex].table, NEBULA_BATCH_GROUP, CoreGraphics::GraphicsPipeline, nullptr);
        CoreGraphics::CmdSetGraphicsPipeline(this->cmdBuf);
        this->activeProgram = params.program;
    }

    Rmlui::RmlUiData data;
    const Math::mat4 mvp = params.identityTransform ? Math::mat4::identity : this->projection * this->transform;
    mvp.storeu(&data.Transform[0][0]);
    data.Translation[0] = translation.x;
    data.Translation[1] = translation.y;
    data.Texture = CoreGraphics::TextureGetBindlessHandle(params.texture != CoreGraphics::InvalidTextureId ? params.texture : CoreGraphics::White2D);
    data.MaskTexture = CoreGraphics::TextureGetBindlessHandle(params.mask != CoreGraphics::InvalidTextureId ? params.mask : CoreGraphics::White2D);
    data.DrawIndex = params.drawIndex;
    data.Flags = params.flags;
    CoreGraphics::CmdPushConstants(this->cmdBuf, CoreGraphics::GraphicsPipeline, 0, sizeof(data), &data);

    CoreGraphics::PrimitiveGroup primitive;
    primitive.SetBaseVertex(this->vertexOffset);
    primitive.SetNumVertices(numVertices);
    primitive.SetBaseIndex(this->indexOffset);
    primitive.SetNumIndices(numIndices);
    CoreGraphics::CmdDraw(this->cmdBuf, primitive);

    this->vertexOffset += numVertices;
    this->indexOffset += numIndices;
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::DrawFullscreen(const DrawParams& params, Rml::Vector2f uvOffset, Rml::Vector2f uvScale)
{
    Rml::Vertex vertices[4];
    FullscreenQuad(vertices, uvOffset, uvScale);
    DrawParams fullscreen = params;
    fullscreen.identityTransform = true;
    this->Draw(vertices, 4, FullscreenIndices, 6, Rml::Vector2f(0.0f), fullscreen);
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::BeginFrame(const CoreGraphics::CmdBufferId frameCmdBuf, const Math::rectangle<int>& viewport, const IndexT frameBufferIndex)
{
    this->cmdBuf = frameCmdBuf;
    this->bufferIndex = frameBufferIndex % this->frames.Size();
    this->vertexOffset = 0;
    this->indexOffset = 0;
    this->drawCount = 0;
    this->scissorEnabled = false;
    this->clipMaskEnabled = false;
    this->stencilTestValue = 0;
    this->transform = Math::mat4::identity;
    this->presentReady = false;
    this->frameActive = true;

    const SizeT newWidth = Math::max(viewport.width(), 1);
    const SizeT newHeight = Math::max(viewport.height(), 1);
    if (newWidth != this->width || newHeight != this->height)
    {
        this->DestroyTargets();
        this->width = newWidth;
        this->height = newHeight;

        CoreGraphics::TextureCreateInfo stencilInfo;
        stencilInfo.name = "RmlUi Stencil";
        stencilInfo.tag = "rmlui"_atm;
        stencilInfo.width = this->width;
        stencilInfo.height = this->height;
        stencilInfo.format = CoreGraphics::PixelFormat::D32S8;
        stencilInfo.usage = CoreGraphics::TextureUsage::Render;
        this->stencil = CoreGraphics::CreateTexture(stencilInfo);
        this->stencilStage = CoreGraphics::PipelineStage::DepthStencilRead;

        const char* postprocessNames[] = { "RmlUi Postprocess Primary", "RmlUi Postprocess Secondary", "RmlUi Postprocess Tertiary", "RmlUi Blend Mask" };
        for (int i = 0; i < 4; i++)
        {
            this->CreateTarget(this->postprocess[i], postprocessNames[i]);
        }
    }

    this->projection = Math::orthooffcenter(0.0f, (float)this->width, (float)this->height, 0.0f, -1.0f, 1.0f);

    n_assert(this->numLayers == 0);
    this->PushLayer();
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::EndFrame()
{
    n_assert(this->numLayers == 1);
    this->EndActivePass();
    this->Transition(*this->layers[0], CoreGraphics::PipelineStage::PixelShaderRead);
    this->numLayers = 0;

    // fullscreen quad for present
    Rml::Vertex vertices[4];
    FullscreenQuad(vertices, Rml::Vector2f(0.0f), Rml::Vector2f(1.0f));
    this->EnsureCapacity(4, 6);
    FrameBuffers& frame = this->frames[this->bufferIndex];
    Memory::Copy(vertices, frame.vertexPtr + this->vertexOffset * sizeof(Rml::Vertex), sizeof(vertices));
    Memory::Copy(FullscreenIndices, frame.indexPtr + this->indexOffset * sizeof(int), sizeof(FullscreenIndices));
    this->presentVertexOffset = this->vertexOffset;
    this->presentIndexOffset = this->indexOffset;
    this->vertexOffset += 4;
    this->indexOffset += 6;
    this->presentReady = true;

    CoreGraphics::BufferFlush(frame.vbo, 0, this->vertexOffset * sizeof(Rml::Vertex));
    CoreGraphics::BufferFlush(frame.ibo, 0, this->indexOffset * sizeof(int));
    if (this->drawCount > 0)
    {
        CoreGraphics::BufferFlush(frame.draws, 0, this->drawCount * sizeof(Rmlui::RmlUiDraw));
    }

    this->frameActive = false;
    this->cmdBuf = CoreGraphics::InvalidCmdBufferId;
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::Present(const CoreGraphics::CmdBufferId presentCmdBuf, const Math::rectangle<int>& viewport)
{
    n_assert(this->presentReady);
    n_assert(this->presentPipeline != CoreGraphics::InvalidPipelineId);

    const FrameBuffers& frame = this->frames[this->bufferIndex];
    CoreGraphics::CmdSetGraphicsPipeline(presentCmdBuf, this->presentPipeline);
    CoreGraphics::CmdSetVertexLayout(presentCmdBuf, this->vertexLayout);
    CoreGraphics::CmdSetResourceTable(presentCmdBuf, frame.table, NEBULA_BATCH_GROUP, CoreGraphics::GraphicsPipeline, nullptr);
    CoreGraphics::CmdSetPrimitiveTopology(presentCmdBuf, CoreGraphics::PrimitiveTopology::TriangleList);
    CoreGraphics::CmdSetVertexBuffer(presentCmdBuf, 0, frame.vbo, 0);
    CoreGraphics::CmdSetIndexBuffer(presentCmdBuf, CoreGraphics::IndexType::Index32, frame.ibo, 0);
    CoreGraphics::CmdSetViewport(presentCmdBuf, viewport, 0);
    CoreGraphics::CmdSetScissorRect(presentCmdBuf, viewport, 0);

    Rmlui::RmlUiData data;
    Memory::Clear(&data, sizeof(data));
    Math::mat4::identity.storeu(&data.Transform[0][0]);
    data.Texture = CoreGraphics::TextureGetBindlessHandle(this->layers[0]->texture);
    data.MaskTexture = data.Texture;
    CoreGraphics::CmdPushConstants(presentCmdBuf, CoreGraphics::GraphicsPipeline, 0, sizeof(data), &data);

    CoreGraphics::PrimitiveGroup primitive;
    primitive.SetBaseVertex(this->presentVertexOffset);
    primitive.SetNumVertices(4);
    primitive.SetBaseIndex(this->presentIndexOffset);
    primitive.SetNumIndices(6);
    CoreGraphics::CmdDraw(presentCmdBuf, primitive);
}

//------------------------------------------------------------------------------
/**
*/
Rml::CompiledGeometryHandle
RmlUiRenderInterface::CompileGeometry(Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices)
{
    Geometry* geo = new Geometry;
    geo->vertices.Resize((SizeT)vertices.size());
    geo->indices.Resize((SizeT)indices.size());
    Memory::Copy(vertices.data(), geo->vertices.Begin(), vertices.size() * sizeof(Rml::Vertex));
    Memory::Copy(indices.data(), geo->indices.Begin(), indices.size() * sizeof(int));
    return reinterpret_cast<Rml::CompiledGeometryHandle>(geo);
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::RenderGeometry(Rml::CompiledGeometryHandle handle, Rml::Vector2f translation, Rml::TextureHandle textureHandle)
{
    n_assert(this->frameActive);
    const Geometry* geo = reinterpret_cast<const Geometry*>(handle);
    this->EnsureTopLayer();

    DrawParams params;
    params.program = this->clipMaskEnabled ? Program_DrawClip : Program_Draw;
    if (textureHandle != 0)
    {
        const Texture* tex = reinterpret_cast<const Texture*>(textureHandle);
        params.texture = tex->image != nullptr ? tex->image->texture : tex->texture;
        params.flags = tex->linear ? FlagLinearTexture : 0;
    }
    if (this->clipMaskEnabled)
    {
        this->SetStencil(this->stencilTestValue);
    }
    this->Draw(geo->vertices.Begin(), geo->vertices.Size(), geo->indices.Begin(), geo->indices.Size(), translation, params);
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::ReleaseGeometry(Rml::CompiledGeometryHandle handle)
{
    delete reinterpret_cast<Geometry*>(handle);
}

//------------------------------------------------------------------------------
/**
    Sources containing a URN of type tex (folder:file:tex) go through the
    resource server, anything else is read as an image file (png, tga, jpg...)
*/
Rml::TextureHandle
RmlUiRenderInterface::LoadTexture(Rml::Vector2i& textureDimensions, const Rml::String& source)
{
    const Util::String path(source.c_str());

    // an image the application draws, made empty here if it hasn't set one yet
    if (path.BeginsWithString("image:"))
    {
        const Util::String name = path.ExtractRange(6, path.Length() - 6);
        IndexT index = this->images.FindIndex(name);
        if (index == InvalidIndex)
        {
            const uint clear = 0;
            this->SetImage(name, 1, 1, &clear);
            index = this->images.FindIndex(name);
        }
        Image* image = this->images.ValueAtIndex(index);
        textureDimensions = { image->width, image->height };
        return reinterpret_cast<Rml::TextureHandle>(new Texture{ CoreGraphics::InvalidTextureId, false, false, image });
    }

    IO::Path urn = IO::Path::Parse(path);
    if (urn.IsFile() && urn.GetType() == "tex")
    {
        CoreGraphics::TextureId tex = Resources::CreateResource(urn, "rmlui"_atm, nullptr, nullptr, { .immediate = true, .stream = false });
        if (tex == CoreGraphics::InvalidTextureId)
        {
            n_warning("RmlUi: failed to load texture '%s'\n", path.AsCharPtr());
            return 0;
        }
        const CoreGraphics::TextureDimensions dims = CoreGraphics::TextureGetDimensions(tex);
        textureDimensions = { dims.width, dims.height };
        return reinterpret_cast<Rml::TextureHandle>(new Texture{ tex, false, true });
    }

    Ptr<IO::Stream> stream = IO::CreateStream(path);
    stream->SetAccessMode(IO::Stream::ReadAccess);
    if (!stream->Open())
    {
        n_warning("RmlUi: failed to open texture '%s'\n", path.AsCharPtr());
        return 0;
    }
    const IO::Stream::Size size = stream->GetSize();
    void* fileData = stream->Map();
    int imageWidth, imageHeight, channels;
    stbi_uc* pixels = stbi_load_from_memory((const stbi_uc*)fileData, (int)size, &imageWidth, &imageHeight, &channels, STBI_rgb_alpha);
    stream->Unmap();
    stream->Close();
    if (pixels == nullptr)
    {
        n_warning("RmlUi: failed to decode texture '%s'\n", path.AsCharPtr());
        return 0;
    }

    // RmlUi works with premultiplied alpha
    const SizeT numPixels = imageWidth * imageHeight;
    for (SizeT i = 0; i < numPixels; i++)
    {
        stbi_uc* p = &pixels[i * 4];
        const uint a = p[3];
        p[0] = (stbi_uc)((p[0] * a + 127) / 255);
        p[1] = (stbi_uc)((p[1] * a + 127) / 255);
        p[2] = (stbi_uc)((p[2] * a + 127) / 255);
    }

    textureDimensions = { imageWidth, imageHeight };
    Rml::TextureHandle handle = this->GenerateTexture({ pixels, (size_t)numPixels * 4 }, textureDimensions);
    stbi_image_free(pixels);
    return handle;
}

//------------------------------------------------------------------------------
/**
    RmlUi hands over premultiplied RGBA8 (font atlases, gradients...), which is
    what the renderer works with
*/
Rml::TextureHandle
RmlUiRenderInterface::GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i sourceDimensions)
{
    n_assert((SizeT)source.size() == sourceDimensions.x * sourceDimensions.y * 4);

    CoreGraphics::TextureCreateInfo texInfo;
    texInfo.name = "RmlUi Texture"_atm;
    texInfo.tag = "rmlui"_atm;
    texInfo.usage = CoreGraphics::TextureUsage::Sample;
    texInfo.type = CoreGraphics::TextureType::Texture2D;
    texInfo.format = CoreGraphics::PixelFormat::R8G8B8A8;
    texInfo.width = sourceDimensions.x;
    texInfo.height = sourceDimensions.y;
    texInfo.data = source.data();
    texInfo.dataSize = source.size();
    CoreGraphics::TextureId tex = CoreGraphics::CreateTexture(texInfo);
    return reinterpret_cast<Rml::TextureHandle>(new Texture{ tex, true, false });
}

//------------------------------------------------------------------------------
/**
    The pixels are premultiplied RGBA8, like GenerateTexture's. A new size
    makes a new texture, otherwise the texture is updated in place on the
    setup command buffer, which runs before this frame's UI is drawn.
*/
void
RmlUiRenderInterface::SetImage(const Util::String& name, SizeT width, SizeT height, const void* premultipliedRGBA)
{
    n_assert(width > 0 && height > 0);
    const SizeT dataSize = width * height * 4;
    IndexT index = this->images.FindIndex(name);
    Image* image;
    if (index == InvalidIndex)
    {
        image = new Image;
        this->images.Add(name, image);
    }
    else
    {
        image = this->images.ValueAtIndex(index);
    }

    if (image->texture == CoreGraphics::InvalidTextureId || image->width != width || image->height != height)
    {
        if (image->texture != CoreGraphics::InvalidTextureId)
        {
            CoreGraphics::DestroyTexture(image->texture);
        }
        CoreGraphics::TextureCreateInfo texInfo;
        texInfo.name = "RmlUi Image"_atm;
        texInfo.tag = "rmlui"_atm;
        texInfo.usage = CoreGraphics::TextureUsage::Sample | CoreGraphics::TextureUsage::TransferDestination;
        texInfo.type = CoreGraphics::TextureType::Texture2D;
        texInfo.format = CoreGraphics::PixelFormat::R8G8B8A8;
        texInfo.width = width;
        texInfo.height = height;
        texInfo.data = premultipliedRGBA;
        texInfo.dataSize = dataSize;
        image->texture = CoreGraphics::CreateTexture(texInfo);
        image->width = width;
        image->height = height;
        return;
    }

    const CoreGraphics::TextureSubresourceInfo subresource(CoreGraphics::ImageBits::ColorBits, 0, 1, 0, 1);
    CoreGraphics::CmdBufferId cmdBuf = CoreGraphics::LockGraphicsSetupCommandBuffer("RmlUi image upload");
    CoreGraphics::CmdBarrier(cmdBuf,
        CoreGraphics::PipelineStage::GraphicsShadersRead,
        CoreGraphics::PipelineStage::TransferWrite,
        CoreGraphics::BarrierDomain::Global,
        { CoreGraphics::TextureBarrierInfo{ image->texture, subresource } });
    CoreGraphics::TextureUpdate(cmdBuf, image->texture, width, height, 0, 0, premultipliedRGBA, dataSize);
    CoreGraphics::CmdBarrier(cmdBuf,
        CoreGraphics::PipelineStage::TransferWrite,
        CoreGraphics::PipelineStage::GraphicsShadersRead,
        CoreGraphics::BarrierDomain::Global,
        { CoreGraphics::TextureBarrierInfo{ image->texture, subresource } });
    CoreGraphics::UnlockGraphicsSetupCommandBuffer(cmdBuf);
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::ReleaseTexture(Rml::TextureHandle handle)
{
    Texture* tex = reinterpret_cast<Texture*>(handle);
    if (tex->image != nullptr)
    {
        // the image stays, SetImage may still update it and another element may show it again
    }
    else if (tex->owned)
    {
        CoreGraphics::DestroyTexture(tex->texture);
    }
    else
    {
        Resources::DiscardResource(tex->texture);
    }
    delete tex;
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::EnableScissorRegion(bool enable)
{
    this->scissorEnabled = enable;
    this->ApplyScissor();
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::SetScissorRegion(Rml::Rectanglei region)
{
    this->scissor = region;
    this->ApplyScissor();
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::EnableClipMask(bool enable)
{
    this->clipMaskEnabled = enable;
}

//------------------------------------------------------------------------------
/**
    Same scheme as RmlUi's GL3 renderer: Set clears the stencil and writes 1,
    SetInverse clears to 1 and writes 0, Intersect increments. Draws then test
    for equality with stencilTestValue.
*/
void
RmlUiRenderInterface::RenderToClipMask(Rml::ClipMaskOperation operation, Rml::CompiledGeometryHandle handle, Rml::Vector2f translation)
{
    n_assert(this->frameActive);
    const Geometry* geo = reinterpret_cast<const Geometry*>(handle);
    this->EnsureTopLayer();

    DrawParams clear;
    clear.program = Program_ClipReplace;

    DrawParams params;
    uint writeValue = 1;
    switch (operation)
    {
    case Rml::ClipMaskOperation::Set:
        this->SetStencil(0);
        this->DrawFullscreen(clear);
        params.program = Program_ClipReplace;
        writeValue = 1;
        this->stencilTestValue = 1;
        break;
    case Rml::ClipMaskOperation::SetInverse:
        this->SetStencil(1);
        this->DrawFullscreen(clear);
        params.program = Program_ClipReplace;
        writeValue = 0;
        this->stencilTestValue = 1;
        break;
    case Rml::ClipMaskOperation::Intersect:
        params.program = Program_ClipIncrement;
        this->stencilTestValue += 1;
        break;
    }

    this->SetStencil(writeValue);
    this->Draw(geo->vertices.Begin(), geo->vertices.Size(), geo->indices.Begin(), geo->indices.Size(), translation, params);
}

//------------------------------------------------------------------------------
/**
    RmlUi matrices are column major with translation in elements 12-14, which
    is the memory layout of Math::mat4
*/
void
RmlUiRenderInterface::SetTransform(const Rml::Matrix4f* newTransform)
{
    if (newTransform != nullptr)
    {
        this->transform.loadu(newTransform->data());
    }
    else
    {
        this->transform = Math::mat4::identity;
    }
}

//------------------------------------------------------------------------------
/**
*/
Rml::LayerHandle
RmlUiRenderInterface::PushLayer()
{
    n_assert(this->numLayers <= this->layers.Size());
    if (this->numLayers == this->layers.Size())
    {
        RenderTarget* layer = new RenderTarget;
        this->CreateTarget(*layer, "RmlUi Layer");
        this->layers.Append(layer);
    }
    this->numLayers++;
    this->BindTarget(*this->layers[this->numLayers - 1], true);
    return (Rml::LayerHandle)(this->numLayers - 1);
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::PopLayer()
{
    n_assert(this->numLayers > 0);
    this->numLayers--;
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::CompositeLayers(Rml::LayerHandle sourceHandle, Rml::LayerHandle destinationHandle, Rml::BlendMode blendMode, Rml::Span<const Rml::CompiledFilterHandle> filters)
{
    RenderTarget& source = *this->layers[(IndexT)sourceHandle];
    RenderTarget& destination = *this->layers[(IndexT)destinationHandle];

    // filters work on postprocess[0], which also leaves the source layer as it was
    this->CopyTarget(source, this->postprocess[0]);
    const Rml::Rectanglei window = this->GetScissorOrTarget();

    for (const Rml::CompiledFilterHandle handle : filters)
    {
        RenderTarget& primary = this->postprocess[0];
        RenderTarget& secondary = this->postprocess[1];
        const CompiledFilter& filter = *reinterpret_cast<const CompiledFilter*>(handle);
        switch (filter.type)
        {
        case FilterType::Passthrough:
        {
            Rmlui::RmlUiDraw draw = EmptyDraw();
            draw.Factor = filter.blendFactor;
            DrawParams params;
            params.program = Program_CopyReplace;
            params.texture = primary.texture;
            params.drawIndex = this->AllocDraw(draw);
            this->Transition(primary, CoreGraphics::PipelineStage::PixelShaderRead);
            this->BindTarget(secondary, false);
            this->DrawFullscreen(params);
            break;
        }
        case FilterType::Blur:
            this->RenderBlur(filter.sigma, primary, secondary, window);
            continue;
        case FilterType::DropShadow:
        {
            Rmlui::RmlUiDraw draw = EmptyDraw();
            const Rml::Colourf color = ToColorf(filter.color);
            for (int i = 0; i < 4; i++)
            {
                draw.Color[i] = color[i];
            }
            SetTexCoordLimits(draw, window, this->width, this->height);

            DrawParams params;
            params.program = Program_DropShadow;
            params.texture = primary.texture;
            params.drawIndex = this->AllocDraw(draw);
            this->Transition(primary, CoreGraphics::PipelineStage::PixelShaderRead);
            this->BindTarget(secondary, false);
            // output at p samples the layer at p - offset
            this->DrawFullscreen(params, -filter.offset / Rml::Vector2f((float)this->width, (float)this->height));

            if (filter.sigma >= 0.5f)
            {
                this->RenderBlur(filter.sigma, secondary, this->postprocess[2], window);
            }

            // the element itself on top of its shadow
            DrawParams over;
            over.program = Program_CopyBlend;
            over.texture = primary.texture;
            over.drawIndex = this->AllocDraw(EmptyDraw());
            this->BindTarget(secondary, false);
            this->DrawFullscreen(over);
            break;
        }
        case FilterType::ColorMatrix:
        {
            Rmlui::RmlUiDraw draw = EmptyDraw();
            // Rml matrices are column major by default, as are the shader matrices
            Memory::Copy(filter.colorMatrix.data(), &draw.ColorMatrix[0][0], sizeof(float) * 16);
            DrawParams params;
            params.program = Program_ColorMatrix;
            params.texture = primary.texture;
            params.drawIndex = this->AllocDraw(draw);
            this->Transition(primary, CoreGraphics::PipelineStage::PixelShaderRead);
            this->BindTarget(secondary, false);
            this->DrawFullscreen(params);
            break;
        }
        case FilterType::MaskImage:
        {
            DrawParams params;
            params.program = Program_BlendMask;
            params.texture = primary.texture;
            params.mask = this->postprocess[3].texture;
            params.drawIndex = this->AllocDraw(EmptyDraw());
            this->Transition(primary, CoreGraphics::PipelineStage::PixelShaderRead);
            this->Transition(this->postprocess[3], CoreGraphics::PipelineStage::PixelShaderRead);
            this->BindTarget(secondary, false);
            this->DrawFullscreen(params);
            break;
        }
        case FilterType::Invalid:
            continue;
        }
        this->EndActivePass();
        std::swap(this->postprocess[0], this->postprocess[1]);
    }

    this->Transition(this->postprocess[0], CoreGraphics::PipelineStage::PixelShaderRead);
    this->BindTarget(destination, false);
    DrawParams params;
    if (blendMode == Rml::BlendMode::Replace)
    {
        params.program = Program_CopyReplace;
    }
    else
    {
        params.program = this->clipMaskEnabled ? Program_CopyBlendClip : Program_CopyBlend;
    }
    params.texture = this->postprocess[0].texture;
    params.drawIndex = this->AllocDraw(EmptyDraw());
    if (this->clipMaskEnabled)
    {
        this->SetStencil(this->stencilTestValue);
    }
    this->DrawFullscreen(params);
}

//------------------------------------------------------------------------------
/**
    Port of RmlUi's GL3 blur: downscale by halving for large sigmas, then a
    separable gaussian, then upscale back into the window
*/
void
RmlUiRenderInterface::RenderBlur(float sigma, RenderTarget& sourceDestination, RenderTarget& temp, const Rml::Rectanglei window)
{
    n_assert(&sourceDestination != &temp);
    // larger blurs are done at a reduced resolution
    constexpr int maxNumPasses = 10;
    constexpr float maxSinglePassSigma = 3.0f;
    const int passLevel = Rml::Math::Clamp(Rml::Math::Log2(int(sigma * (2.0f / maxSinglePassSigma))), 0, maxNumPasses);
    sigma = Rml::Math::Clamp(sigma / float(1 << passLevel), 0.0f, maxSinglePassSigma);

    const bool originalScissorEnabled = this->scissorEnabled;
    const Rml::Rectanglei originalScissor = this->scissor;
    auto setScissor = [this](Rml::Rectanglei rect)
    {
        this->scissorEnabled = true;
        this->scissor = rect;
        this->ApplyScissor();
    };
    auto setViewport = [this](int x0, int y0, int x1, int y1)
    {
        CoreGraphics::CmdSetViewport(this->cmdBuf, Math::rectangle<int>(x0, y0, x1, y1), 0);
    };
    auto copyParams = [this](RenderTarget& from, float factor)
    {
        Rmlui::RmlUiDraw draw = EmptyDraw();
        draw.Factor = factor;
        DrawParams params;
        params.program = Program_CopyReplace;
        params.texture = from.texture;
        params.drawIndex = this->AllocDraw(draw);
        return params;
    };

    // Downscale by iterative half-scaling with bilinear filtering
    Rml::Rectanglei scissorRect = window;
    const Rml::Vector2f uvScaling =
    {
        (this->width % 2 == 1) ? (1.0f - 1.0f / float(this->width)) : 1.0f,
        (this->height % 2 == 1) ? (1.0f - 1.0f / float(this->height)) : 1.0f
    };
    for (int i = 0; i < passLevel; i++)
    {
        scissorRect.p0 = (scissorRect.p0 + Rml::Vector2i(1)) / 2;
        scissorRect.p1 = Rml::Math::Max(scissorRect.p1 / 2, scissorRect.p0);
        const bool fromSource = (i % 2 == 0);
        RenderTarget& from = fromSource ? sourceDestination : temp;
        RenderTarget& to = fromSource ? temp : sourceDestination;

        const DrawParams params = copyParams(from, 1.0f);
        this->Transition(from, CoreGraphics::PipelineStage::PixelShaderRead);
        this->BindTarget(to, false);
        setViewport(0, 0, this->width / 2, this->height / 2);
        setScissor(scissorRect);
        this->DrawFullscreen(params, Rml::Vector2f(0.0f), uvScaling);
    }

    // Make sure the data ends up in temp
    if (passLevel % 2 == 0)
    {
        const DrawParams params = copyParams(sourceDestination, 1.0f);
        this->Transition(sourceDestination, CoreGraphics::PipelineStage::PixelShaderRead);
        this->BindTarget(temp, false);
        setScissor(scissorRect);
        this->DrawFullscreen(params);
    }

    Rmlui::RmlUiDraw blur = EmptyDraw();
    float weights[BlurNumWeights];
    float normalization = 0.0f;
    for (int i = 0; i < BlurNumWeights; i++)
    {
        if (Rml::Math::Absolute(sigma) < 0.1f)
        {
            weights[i] = float(i == 0);
        }
        else
        {
            weights[i] = Rml::Math::Exp(-float(i * i) / (2.0f * sigma * sigma)) / (Rml::Math::SquareRoot(2.0f * Rml::Math::RMLUI_PI) * sigma);
        }
        normalization += (i == 0 ? 1.0f : 2.0f) * weights[i];
    }
    for (int i = 0; i < BlurNumWeights; i++)
    {
        blur.Weights[i] = weights[i] / normalization;
    }
    SetTexCoordLimits(blur, scissorRect, this->width, this->height);

    // Vertical pass, temp -> sourceDestination
    {
        Rmlui::RmlUiDraw vertical = blur;
        vertical.TexelOffset[0] = 0.0f;
        vertical.TexelOffset[1] = 1.0f / float(this->height);
        DrawParams params;
        params.program = Program_Blur;
        params.texture = temp.texture;
        params.drawIndex = this->AllocDraw(vertical);
        this->Transition(temp, CoreGraphics::PipelineStage::PixelShaderRead);
        this->BindTarget(sourceDestination, false);
        setScissor(scissorRect);
        this->DrawFullscreen(params);
    }

    // Horizontal pass, sourceDestination -> temp. A 1px transparent border avoids bleeding when upscaling
    {
        const DrawParams clear = copyParams(sourceDestination, 0.0f);
        this->Transition(sourceDestination, CoreGraphics::PipelineStage::PixelShaderRead);
        this->BindTarget(temp, false);
        setScissor(scissorRect.Extend(1).Intersect(Rml::Rectanglei::FromSize(Rml::Vector2i(this->width, this->height))));
        this->DrawFullscreen(clear);

        Rmlui::RmlUiDraw horizontal = blur;
        horizontal.TexelOffset[0] = 1.0f / float(this->width);
        horizontal.TexelOffset[1] = 0.0f;
        DrawParams params;
        params.program = Program_Blur;
        params.texture = sourceDestination.texture;
        params.drawIndex = this->AllocDraw(horizontal);
        setScissor(scissorRect);
        this->DrawFullscreen(params);
    }

    // Upscale the blurred region back into the window, then by an exact power of two for stability
    {
        const Rml::Vector2f size((float)this->width, (float)this->height);
        const Rml::Vector2f uvOffset = Rml::Vector2f(scissorRect.p0) / size;
        const Rml::Vector2f uvScale = Rml::Vector2f(scissorRect.p1 - scissorRect.p0) / size;

        const DrawParams params = copyParams(temp, 1.0f);
        this->Transition(temp, CoreGraphics::PipelineStage::PixelShaderRead);
        this->BindTarget(sourceDestination, false);
        setScissor(window);

        setViewport(window.Left(), window.Top(), window.Right(), window.Bottom());
        this->DrawFullscreen(params, uvOffset, uvScale);
        const Rml::Vector2i targetMin = scissorRect.p0 * (1 << passLevel);
        const Rml::Vector2i targetMax = scissorRect.p1 * (1 << passLevel);
        if (targetMin != window.p0 || targetMax != window.p1)
        {
            setViewport(targetMin.x, targetMin.y, targetMax.x, targetMax.y);
            this->DrawFullscreen(params, uvOffset, uvScale);
        }
    }

    // Restore render state
    setViewport(0, 0, this->width, this->height);
    this->scissorEnabled = originalScissorEnabled;
    this->scissor = originalScissor;
    this->ApplyScissor();
}

//------------------------------------------------------------------------------
/**
    Copies the scissor region of the top layer into a new texture, used by
    RmlUi for box-shadow
*/
Rml::TextureHandle
RmlUiRenderInterface::SaveLayerAsTexture()
{
    const Rml::Rectanglei bounds = this->GetScissorOrTarget();
    n_assert(bounds.Valid() && bounds.Width() > 0 && bounds.Height() > 0);

    CoreGraphics::TextureCreateInfo texInfo;
    texInfo.name = "RmlUi Layer Texture"_atm;
    texInfo.tag = "rmlui"_atm;
    texInfo.width = bounds.Width();
    texInfo.height = bounds.Height();
    texInfo.format = CoreGraphics::PixelFormat::R8G8B8A8;
    texInfo.usage = CoreGraphics::TextureUsage::Render | CoreGraphics::TextureUsage::TransferDestination;
    CoreGraphics::TextureId tex = CoreGraphics::CreateTexture(texInfo);

    RenderTarget& top = *this->layers[this->numLayers - 1];
    this->EndActivePass();
    this->Transition(top, CoreGraphics::PipelineStage::TransferRead);
    CoreGraphics::CmdBarrier(this->cmdBuf, CoreGraphics::PipelineStage::AllShadersRead, CoreGraphics::PipelineStage::TransferWrite, CoreGraphics::BarrierDomain::Global,
    {
        CoreGraphics::TextureBarrierInfo{ tex, CoreGraphics::TextureSubresourceInfo::Texture(CoreGraphics::ImageBits::ColorBits) }
    });
    CoreGraphics::CmdCopy(this->cmdBuf,
        top.texture, { CoreGraphics::TextureCopy{ .region = Math::rectangle<SizeT>(bounds.Left(), bounds.Top(), bounds.Right(), bounds.Bottom()) } },
        tex, { CoreGraphics::TextureCopy{ .region = Math::rectangle<SizeT>(0, 0, bounds.Width(), bounds.Height()) } });
    CoreGraphics::CmdBarrier(this->cmdBuf, CoreGraphics::PipelineStage::TransferWrite, CoreGraphics::PipelineStage::PixelShaderRead, CoreGraphics::BarrierDomain::Global,
    {
        CoreGraphics::TextureBarrierInfo{ tex, CoreGraphics::TextureSubresourceInfo::Texture(CoreGraphics::ImageBits::ColorBits) }
    });

    return reinterpret_cast<Rml::TextureHandle>(new Texture{ tex, true, false });
}

//------------------------------------------------------------------------------
/**
*/
Rml::CompiledFilterHandle
RmlUiRenderInterface::SaveLayerAsMaskImage()
{
    this->CopyTarget(*this->layers[this->numLayers - 1], this->postprocess[3]);
    CompiledFilter* filter = new CompiledFilter;
    filter->type = FilterType::MaskImage;
    return reinterpret_cast<Rml::CompiledFilterHandle>(filter);
}

//------------------------------------------------------------------------------
/**
    Filter parameters as in RmlUi's GL3 renderer
*/
Rml::CompiledFilterHandle
RmlUiRenderInterface::CompileFilter(const Rml::String& name, const Rml::Dictionary& parameters)
{
    CompiledFilter filter;

    if (name == "opacity")
    {
        filter.type = FilterType::Passthrough;
        filter.blendFactor = Rml::Get(parameters, "value", 1.0f);
    }
    else if (name == "blur")
    {
        filter.type = FilterType::Blur;
        filter.sigma = Rml::Get(parameters, "sigma", 1.0f);
    }
    else if (name == "drop-shadow")
    {
        filter.type = FilterType::DropShadow;
        filter.sigma = Rml::Get(parameters, "sigma", 0.0f);
        filter.color = Rml::Get(parameters, "color", Rml::Colourb()).ToPremultiplied();
        filter.offset = Rml::Get(parameters, "offset", Rml::Vector2f(0.0f));
    }
    else if (name == "brightness")
    {
        filter.type = FilterType::ColorMatrix;
        const float value = Rml::Get(parameters, "value", 1.0f);
        filter.colorMatrix = Rml::Matrix4f::Diag(value, value, value, 1.0f);
    }
    else if (name == "contrast")
    {
        filter.type = FilterType::ColorMatrix;
        const float value = Rml::Get(parameters, "value", 1.0f);
        const float grayness = 0.5f - 0.5f * value;
        filter.colorMatrix = Rml::Matrix4f::Diag(value, value, value, 1.0f);
        filter.colorMatrix.SetColumn(3, Rml::Vector4f(grayness, grayness, grayness, 1.0f));
    }
    else if (name == "invert")
    {
        filter.type = FilterType::ColorMatrix;
        const float value = Rml::Math::Clamp(Rml::Get(parameters, "value", 1.0f), 0.0f, 1.0f);
        const float inverted = 1.0f - 2.0f * value;
        filter.colorMatrix = Rml::Matrix4f::Diag(inverted, inverted, inverted, 1.0f);
        filter.colorMatrix.SetColumn(3, Rml::Vector4f(value, value, value, 1.0f));
    }
    else if (name == "grayscale")
    {
        filter.type = FilterType::ColorMatrix;
        const float value = Rml::Get(parameters, "value", 1.0f);
        const float rev = 1.0f - value;
        const Rml::Vector3f gray = value * Rml::Vector3f(0.2126f, 0.7152f, 0.0722f);
        filter.colorMatrix = Rml::Matrix4f::FromRows(
            { gray.x + rev, gray.y, gray.z, 0.0f },
            { gray.x, gray.y + rev, gray.z, 0.0f },
            { gray.x, gray.y, gray.z + rev, 0.0f },
            { 0.0f, 0.0f, 0.0f, 1.0f });
    }
    else if (name == "sepia")
    {
        filter.type = FilterType::ColorMatrix;
        const float value = Rml::Get(parameters, "value", 1.0f);
        const float rev = 1.0f - value;
        const Rml::Vector3f r = value * Rml::Vector3f(0.393f, 0.769f, 0.189f);
        const Rml::Vector3f g = value * Rml::Vector3f(0.349f, 0.686f, 0.168f);
        const Rml::Vector3f b = value * Rml::Vector3f(0.272f, 0.534f, 0.131f);
        filter.colorMatrix = Rml::Matrix4f::FromRows(
            { r.x + rev, r.y, r.z, 0.0f },
            { g.x, g.y + rev, g.z, 0.0f },
            { b.x, b.y, b.z + rev, 0.0f },
            { 0.0f, 0.0f, 0.0f, 1.0f });
    }
    else if (name == "hue-rotate")
    {
        filter.type = FilterType::ColorMatrix;
        const float value = Rml::Get(parameters, "value", 1.0f);
        const float s = Rml::Math::Sin(value);
        const float c = Rml::Math::Cos(value);
        filter.colorMatrix = Rml::Matrix4f::FromRows(
            { 0.213f + 0.787f * c - 0.213f * s, 0.715f - 0.715f * c - 0.715f * s, 0.072f - 0.072f * c + 0.928f * s, 0.0f },
            { 0.213f - 0.213f * c + 0.143f * s, 0.715f + 0.285f * c + 0.140f * s, 0.072f - 0.072f * c - 0.283f * s, 0.0f },
            { 0.213f - 0.213f * c - 0.787f * s, 0.715f - 0.715f * c + 0.715f * s, 0.072f + 0.928f * c + 0.072f * s, 0.0f },
            { 0.0f, 0.0f, 0.0f, 1.0f });
    }
    else if (name == "saturate")
    {
        filter.type = FilterType::ColorMatrix;
        const float value = Rml::Get(parameters, "value", 1.0f);
        filter.colorMatrix = Rml::Matrix4f::FromRows(
            { 0.213f + 0.787f * value, 0.715f - 0.715f * value, 0.072f - 0.072f * value, 0.0f },
            { 0.213f - 0.213f * value, 0.715f + 0.285f * value, 0.072f - 0.072f * value, 0.0f },
            { 0.213f - 0.213f * value, 0.715f - 0.715f * value, 0.072f + 0.928f * value, 0.0f },
            { 0.0f, 0.0f, 0.0f, 1.0f });
    }

    if (filter.type == FilterType::Invalid)
    {
        Rml::Log::Message(Rml::Log::LT_WARNING, "Unsupported filter type '%s'.", name.c_str());
        return 0;
    }
    return reinterpret_cast<Rml::CompiledFilterHandle>(new CompiledFilter(filter));
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::ReleaseFilter(Rml::CompiledFilterHandle filter)
{
    delete reinterpret_cast<CompiledFilter*>(filter);
}

//------------------------------------------------------------------------------
/**
    Linear, radial and conic gradients (repeating or not)
*/
Rml::CompiledShaderHandle
RmlUiRenderInterface::CompileShader(const Rml::String& name, const Rml::Dictionary& parameters)
{
    CompiledShader* compiled = new CompiledShader;
    compiled->draw = EmptyDraw();
    Rmlui::RmlUiDraw& draw = compiled->draw;
    const bool repeating = Rml::Get(parameters, "repeating", false);

    if (name == "linear-gradient")
    {
        draw.Func = repeating ? Gradient_RepeatingLinear : Gradient_Linear;
        const Rml::Vector2f p0 = Rml::Get(parameters, "p0", Rml::Vector2f(0.0f));
        const Rml::Vector2f p1 = Rml::Get(parameters, "p1", Rml::Vector2f(0.0f));
        draw.P[0] = p0.x; draw.P[1] = p0.y;
        draw.V[0] = p1.x - p0.x; draw.V[1] = p1.y - p0.y;
    }
    else if (name == "radial-gradient")
    {
        draw.Func = repeating ? Gradient_RepeatingRadial : Gradient_Radial;
        const Rml::Vector2f center = Rml::Get(parameters, "center", Rml::Vector2f(0.0f));
        const Rml::Vector2f v = Rml::Vector2f(1.0f) / Rml::Get(parameters, "radius", Rml::Vector2f(1.0f));
        draw.P[0] = center.x; draw.P[1] = center.y;
        draw.V[0] = v.x; draw.V[1] = v.y;
    }
    else if (name == "conic-gradient")
    {
        draw.Func = repeating ? Gradient_RepeatingConic : Gradient_Conic;
        const Rml::Vector2f center = Rml::Get(parameters, "center", Rml::Vector2f(0.0f));
        const float angle = Rml::Get(parameters, "angle", 0.0f);
        draw.P[0] = center.x; draw.P[1] = center.y;
        draw.V[0] = Rml::Math::Cos(angle); draw.V[1] = Rml::Math::Sin(angle);
    }
    else
    {
        Rml::Log::Message(Rml::Log::LT_WARNING, "Unsupported shader type '%s'.", name.c_str());
        delete compiled;
        return 0;
    }

    auto it = parameters.find("color_stop_list");
    n_assert2(it != parameters.end() && it->second.GetType() == Rml::Variant::COLORSTOPLIST, "RmlUi: gradients always come with a color stop list");
    const Rml::ColorStopList& stops = it->second.GetReference<Rml::ColorStopList>();
    const int numStops = Rml::Math::Min((int)stops.size(), MaxNumStops);
    draw.NumStops = numStops;
    for (int i = 0; i < numStops; i++)
    {
        const Rml::Colourf color = ToColorf(stops[i].color);
        for (int c = 0; c < 4; c++)
        {
            draw.StopColors[i][c] = color[c];
        }
        draw.StopPositions[i / 4][i % 4] = stops[i].position.number;
    }
    return reinterpret_cast<Rml::CompiledShaderHandle>(compiled);
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::RenderShader(Rml::CompiledShaderHandle shaderHandle, Rml::CompiledGeometryHandle geometryHandle, Rml::Vector2f translation, Rml::TextureHandle)
{
    n_assert(this->frameActive);
    const CompiledShader* compiled = reinterpret_cast<const CompiledShader*>(shaderHandle);
    const Geometry* geo = reinterpret_cast<const Geometry*>(geometryHandle);
    this->EnsureTopLayer();

    DrawParams params;
    params.program = this->clipMaskEnabled ? Program_GradientClip : Program_Gradient;
    params.drawIndex = this->AllocDraw(compiled->draw);
    if (this->clipMaskEnabled)
    {
        this->SetStencil(this->stencilTestValue);
    }
    this->Draw(geo->vertices.Begin(), geo->vertices.Size(), geo->indices.Begin(), geo->indices.Size(), translation, params);
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::ReleaseShader(Rml::CompiledShaderHandle handle)
{
    delete reinterpret_cast<CompiledShader*>(handle);
}

} // namespace RmlUi
