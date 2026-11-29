//------------------------------------------------------------------------------
//  backend/rmluirenderinterface.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "render/stdneb.h"
#include "rmluirenderinterface.h"
#include "coregraphics/shader.h"
#include "coregraphics/graphicsdevice.h"
#include "resources/resourceserver.h"
#include "io/ioserver.h"
#include "io/stream.h"
#include "io/path.h"
#include "stb_image.h"

#include "gpulang/rmlui/rmlui.h"

#include <RmlUi/Core/Vertex.h>

namespace RmlUi
{

static_assert(sizeof(Rml::Vertex) == 20, "RmlUi vertex layout changed, update the vertex layout");

//------------------------------------------------------------------------------
/**
*/
RmlUiRenderInterface::RmlUiRenderInterface()
    : shader(CoreGraphics::InvalidShaderId)
    , program(CoreGraphics::InvalidShaderProgramId)
    , pipeline(CoreGraphics::InvalidPipelineId)
    , vertexLayout(CoreGraphics::InvalidVertexLayoutId)
    , resourceTable(CoreGraphics::InvalidResourceTableId)
    , cmdBuf(CoreGraphics::InvalidCmdBufferId)
    , bufferIndex(0)
    , vertexOffset(0)
    , indexOffset(0)
    , scissorEnabled(false)
    , hasTransform(false)
{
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
    this->shader = CoreGraphics::ShaderGet("shd:rmlui.gplb");
    this->program = CoreGraphics::ShaderGetProgram(this->shader, CoreGraphics::ShaderFeatureMask("Static"));
    this->resourceTable = CoreGraphics::ShaderCreateResourceTable(this->shader, NEBULA_BATCH_GROUP);
    CoreGraphics::ResourceTableCommitChanges(this->resourceTable);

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
        frame.vbo = CreateStreamBuffer("RmlUi VBO", CoreGraphics::BufferUsage::Vertex, sizeof(Rml::Vertex), frame.vertexCapacity, frame.vertexPtr);
        frame.ibo = CreateStreamBuffer("RmlUi IBO", CoreGraphics::BufferUsage::Index, sizeof(int), frame.indexCapacity, frame.indexPtr);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::Discard()
{
    for (FrameBuffers& frame : this->frames)
    {
        CoreGraphics::BufferUnmap(frame.vbo);
        CoreGraphics::DestroyBuffer(frame.vbo);
        CoreGraphics::BufferUnmap(frame.ibo);
        CoreGraphics::DestroyBuffer(frame.ibo);
    }
    this->frames.Clear();

    if (this->pipeline != CoreGraphics::InvalidPipelineId)
    {
        CoreGraphics::DestroyGraphicsPipeline(this->pipeline);
        this->pipeline = CoreGraphics::InvalidPipelineId;
    }
    CoreGraphics::DestroyResourceTable(this->resourceTable);
    this->resourceTable = CoreGraphics::InvalidResourceTableId;
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::CreatePipeline(const CoreGraphics::RenderPassId pass)
{
    if (this->pipeline != CoreGraphics::InvalidPipelineId)
    {
        CoreGraphics::DestroyGraphicsPipeline(this->pipeline);
    }
    CoreGraphics::InputAssemblyKey inputAssembly{ CoreGraphics::PrimitiveTopology::TriangleList, false };
    this->pipeline = CoreGraphics::CreateGraphicsPipeline({ this->program, CoreGraphics::InvalidPassId, 0, pass, inputAssembly });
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
RmlUiRenderInterface::BeginFrame(const CoreGraphics::CmdBufferId cmdBuf, const Math::rectangle<int>& viewport, const IndexT bufferIndex)
{
    this->cmdBuf = cmdBuf;
    this->viewport = viewport;
    this->bufferIndex = bufferIndex % this->frames.Size();
    this->vertexOffset = 0;
    this->indexOffset = 0;
    this->scissorEnabled = false;
    this->hasTransform = false;
    this->transform = Math::mat4::identity;

    const FrameBuffers& frame = this->frames[this->bufferIndex];

#if __VULKAN__
    this->projection = Math::orthooffcenter(0.0f, (float)viewport.width(), (float)viewport.height(), 0.0f, -1.0f, 1.0f);
#else
    this->projection = Math::orthooffcenter(0.0f, (float)viewport.width(), 0.0f, (float)viewport.height(), -1.0f, 1.0f);
#endif

    CoreGraphics::CmdSetGraphicsPipeline(cmdBuf, this->pipeline);
    CoreGraphics::CmdSetVertexLayout(cmdBuf, this->vertexLayout);
    CoreGraphics::CmdSetResourceTable(cmdBuf, this->resourceTable, NEBULA_BATCH_GROUP, CoreGraphics::GraphicsPipeline, nullptr);
    CoreGraphics::CmdSetPrimitiveTopology(cmdBuf, CoreGraphics::PrimitiveTopology::TriangleList);
    CoreGraphics::CmdSetViewport(cmdBuf, viewport, 0);
    CoreGraphics::CmdSetScissorRect(cmdBuf, viewport, 0);
    CoreGraphics::CmdSetVertexBuffer(cmdBuf, 0, frame.vbo, 0);
    CoreGraphics::CmdSetIndexBuffer(cmdBuf, CoreGraphics::IndexType::Index32, frame.ibo, 0);
    this->ApplyTransform();
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::EndFrame()
{
    FrameBuffers& frame = this->frames[this->bufferIndex];
    if (this->vertexOffset > 0)
    {
        CoreGraphics::BufferFlush(frame.vbo, 0, this->vertexOffset * sizeof(Rml::Vertex));
        CoreGraphics::BufferFlush(frame.ibo, 0, this->indexOffset * sizeof(int));
    }
    this->cmdBuf = CoreGraphics::InvalidCmdBufferId;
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
        frame.vbo = CreateStreamBuffer("RmlUi VBO", CoreGraphics::BufferUsage::Vertex, sizeof(Rml::Vertex), frame.vertexCapacity, frame.vertexPtr);
        this->vertexOffset = 0;
        rebind = true;
    }
    if (this->indexOffset + numIndices > frame.indexCapacity)
    {
        CoreGraphics::BufferFlush(frame.ibo, 0, this->indexOffset * sizeof(int));
        CoreGraphics::BufferUnmap(frame.ibo);
        CoreGraphics::DestroyBuffer(frame.ibo);
        frame.indexCapacity = Math::max(frame.indexCapacity * 2, numIndices * 2);
        frame.ibo = CreateStreamBuffer("RmlUi IBO", CoreGraphics::BufferUsage::Index, sizeof(int), frame.indexCapacity, frame.indexPtr);
        this->indexOffset = 0;
        rebind = true;
    }
    if (rebind)
    {
        CoreGraphics::CmdSetVertexBuffer(this->cmdBuf, 0, frame.vbo, 0);
        CoreGraphics::CmdSetIndexBuffer(this->cmdBuf, CoreGraphics::IndexType::Index32, frame.ibo, 0);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::ApplyTransform()
{
    Rmlui::RmlUiData data;
    Math::mat4 mvp = this->hasTransform ? this->projection * this->transform : this->projection;
    mvp.storeu(&data.Transform[0][0]);
    CoreGraphics::CmdPushConstants(this->cmdBuf, CoreGraphics::GraphicsPipeline, offsetof(Rmlui::RmlUiData, Transform), sizeof(data.Transform), &data.Transform);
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
    n_assert(this->cmdBuf != CoreGraphics::InvalidCmdBufferId);
    const Geometry* geo = reinterpret_cast<const Geometry*>(handle);
    if (geo->indices.IsEmpty())
    {
        return;
    }

    this->EnsureCapacity(geo->vertices.Size(), geo->indices.Size());
    FrameBuffers& frame = this->frames[this->bufferIndex];

    Memory::Copy(geo->vertices.Begin(), frame.vertexPtr + this->vertexOffset * sizeof(Rml::Vertex), geo->vertices.ByteSize());
    Memory::Copy(geo->indices.Begin(), frame.indexPtr + this->indexOffset * sizeof(int), geo->indices.ByteSize());

    CoreGraphics::TextureId tex = CoreGraphics::White2D;
    if (textureHandle != 0)
    {
        tex = reinterpret_cast<const Texture*>(textureHandle)->texture;
    }

    Rmlui::RmlUiData data;
    data.Translation[0] = translation.x;
    data.Translation[1] = translation.y;
    data.Texture = CoreGraphics::TextureGetBindlessHandle(tex);
    CoreGraphics::CmdPushConstants(this->cmdBuf, CoreGraphics::GraphicsPipeline, offsetof(Rmlui::RmlUiData, Translation), sizeof(data.Translation), &data.Translation);
    CoreGraphics::CmdPushConstants(this->cmdBuf, CoreGraphics::GraphicsPipeline, offsetof(Rmlui::RmlUiData, Texture), sizeof(data.Texture), &data.Texture);

    CoreGraphics::PrimitiveGroup primitive;
    primitive.SetBaseVertex(this->vertexOffset);
    primitive.SetNumVertices(geo->vertices.Size());
    primitive.SetBaseIndex(this->indexOffset);
    primitive.SetNumIndices(geo->indices.Size());
    CoreGraphics::CmdDraw(this->cmdBuf, primitive);

    this->vertexOffset += geo->vertices.Size();
    this->indexOffset += geo->indices.Size();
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

    IO::Path urn = IO::Path::Parse(path);
    if (urn.IsFile() && urn.GetType() == "tex")
    {
        CoreGraphics::TextureId tex = Resources::CreateResource(urn, "rmlui"_atm, nullptr, nullptr, { .immediate = true, .stream = false });
        if (tex == CoreGraphics::InvalidTextureId)
            return 0;
        const CoreGraphics::TextureDimensions dims = CoreGraphics::TextureGetDimensions(tex);
        textureDimensions = { dims.width, dims.height };
        return reinterpret_cast<Rml::TextureHandle>(new Texture{ tex, false });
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
    int width, height, channels;
    stbi_uc* pixels = stbi_load_from_memory((const stbi_uc*)fileData, (int)size, &width, &height, &channels, STBI_rgb_alpha);
    stream->Unmap();
    stream->Close();
    if (pixels == nullptr)
    {
        n_warning("RmlUi: failed to decode texture '%s'\n", path.AsCharPtr());
        return 0;
    }

    CoreGraphics::TextureCreateInfo texInfo;
    texInfo.name = path;
    texInfo.tag = "rmlui"_atm;
    texInfo.usage = CoreGraphics::TextureUsage::Sample;
    texInfo.type = CoreGraphics::TextureType::Texture2D;
    texInfo.format = CoreGraphics::PixelFormat::SRGBA8;
    texInfo.width = width;
    texInfo.height = height;
    texInfo.data = pixels;
    texInfo.dataSize = width * height * 4;
    CoreGraphics::TextureId tex = CoreGraphics::CreateTexture(texInfo);
    stbi_image_free(pixels);

    textureDimensions = { width, height };
    return reinterpret_cast<Rml::TextureHandle>(new Texture{ tex, true });
}

//------------------------------------------------------------------------------
/**
    RmlUi hands over premultiplied RGBA8 (font atlases, gradients...). Textures
    are kept with straight alpha so the sRGB decode on sampling is correct, the
    shader premultiplies after sampling.
*/
Rml::TextureHandle
RmlUiRenderInterface::GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i sourceDimensions)
{
    const SizeT numPixels = sourceDimensions.x * sourceDimensions.y;
    n_assert((SizeT)source.size() == numPixels * 4);

    Util::Array<Rml::byte> straight;
    straight.Resize(numPixels * 4);
    for (SizeT i = 0; i < numPixels; i++)
    {
        const Rml::byte* src = &source[i * 4];
        Rml::byte* dst = &straight[i * 4];
        const uint a = src[3];
        if (a == 0)
        {
            dst[0] = dst[1] = dst[2] = dst[3] = 0;
            continue;
        }
        dst[0] = (Rml::byte)Math::min(255u, (src[0] * 255u + a / 2) / a);
        dst[1] = (Rml::byte)Math::min(255u, (src[1] * 255u + a / 2) / a);
        dst[2] = (Rml::byte)Math::min(255u, (src[2] * 255u + a / 2) / a);
        dst[3] = (Rml::byte)a;
    }

    CoreGraphics::TextureCreateInfo texInfo;
    texInfo.name = "RmlUi Generated Texture"_atm;
    texInfo.tag = "rmlui"_atm;
    texInfo.usage = CoreGraphics::TextureUsage::Sample;
    texInfo.type = CoreGraphics::TextureType::Texture2D;
    texInfo.format = CoreGraphics::PixelFormat::SRGBA8;
    texInfo.width = sourceDimensions.x;
    texInfo.height = sourceDimensions.y;
    texInfo.data = straight.Begin();
    texInfo.dataSize = straight.ByteSize();
    CoreGraphics::TextureId tex = CoreGraphics::CreateTexture(texInfo);
    return reinterpret_cast<Rml::TextureHandle>(new Texture{ tex, true });
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::ReleaseTexture(Rml::TextureHandle handle)
{
    Texture* tex = reinterpret_cast<Texture*>(handle);
    if (tex->owned)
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
    if (this->cmdBuf == CoreGraphics::InvalidCmdBufferId)
    {
        return;
    }
    CoreGraphics::CmdSetScissorRect(this->cmdBuf, enable ? this->scissor : this->viewport, 0);
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRenderInterface::SetScissorRegion(Rml::Rectanglei region)
{
    this->scissor = Math::rectangle<int>(
        this->viewport.left + region.Left(),
        this->viewport.top + region.Top(),
        this->viewport.left + region.Right(),
        this->viewport.top + region.Bottom()
    );
    if (this->scissorEnabled && this->cmdBuf != CoreGraphics::InvalidCmdBufferId)
    {
        CoreGraphics::CmdSetScissorRect(this->cmdBuf, this->scissor, 0);
    }
}

//------------------------------------------------------------------------------
/**
    RmlUi matrices are column major with translation in elements 12-14, which
    is the memory layout of Math::mat4
*/
void
RmlUiRenderInterface::SetTransform(const Rml::Matrix4f* transform)
{
    this->hasTransform = transform != nullptr;
    if (transform != nullptr)
    {
        this->transform.loadu(transform->data());
    }
    if (this->cmdBuf != CoreGraphics::InvalidCmdBufferId)
    {
        this->ApplyTransform();
    }
}

} // namespace RmlUi
