#pragma once
//------------------------------------------------------------------------------
/**
    @class RmlUi::RmlUiRenderInterface

    Implements the RmlUi render interface on top of CoreGraphics.

    Compiled geometry is kept on the CPU and streamed into per-frame vertex and
    index buffers while the context renders, the draws are recorded straight
    into the command buffer of the UI subgraph.

    Not implemented yet: clip masks (stencil), layers, filters and shaders.
    RmlUi falls back to rendering without them.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include <RmlUi/Core/RenderInterface.h>
#include "coregraphics/buffer.h"
#include "coregraphics/texture.h"
#include "coregraphics/commandbuffer.h"
#include "coregraphics/pipeline.h"
#include "coregraphics/vertexlayout.h"
#include "coregraphics/resourcetable.h"
#include "math/mat4.h"
#include "math/rectangle.h"
#include "util/fixedarray.h"

namespace RmlUi
{

class RmlUiRenderInterface : public Rml::RenderInterface
{
public:
    /// constructor
    RmlUiRenderInterface();
    /// destructor
    ~RmlUiRenderInterface() override;

    /// setup GPU resources
    void Setup();
    /// discard GPU resources
    void Discard();
    /// (re)create the pipeline for the pass the UI renders in
    void CreatePipeline(const CoreGraphics::RenderPassId pass);

    /// start recording draws for this frame
    void BeginFrame(const CoreGraphics::CmdBufferId cmdBuf, const Math::rectangle<int>& viewport, const IndexT bufferIndex);
    /// finish recording draws for this frame
    void EndFrame();

    /// Rml::RenderInterface
    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices) override;
    ///
    void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation, Rml::TextureHandle texture) override;
    ///
    void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override;

    ///
    Rml::TextureHandle LoadTexture(Rml::Vector2i& textureDimensions, const Rml::String& source) override;
    ///
    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i sourceDimensions) override;
    ///
    void ReleaseTexture(Rml::TextureHandle texture) override;

    ///
    void EnableScissorRegion(bool enable) override;
    ///
    void SetScissorRegion(Rml::Rectanglei region) override;
    ///
    void SetTransform(const Rml::Matrix4f* transform) override;

private:
    struct Geometry
    {
        Util::Array<Rml::Vertex> vertices;
        Util::Array<int> indices;
    };

    struct Texture
    {
        CoreGraphics::TextureId texture;
        bool owned;
    };

    struct FrameBuffers
    {
        CoreGraphics::BufferId vbo = CoreGraphics::InvalidBufferId;
        CoreGraphics::BufferId ibo = CoreGraphics::InvalidBufferId;
        byte* vertexPtr = nullptr;
        byte* indexPtr = nullptr;
        SizeT vertexCapacity = 0;
        SizeT indexCapacity = 0;
    };

    /// grow the current frame buffers to hold at least this many vertices and indices
    void EnsureCapacity(SizeT numVertices, SizeT numIndices);
    /// create a buffer and map it
    static CoreGraphics::BufferId CreateStreamBuffer(const char* name, CoreGraphics::BufferUsage usage, SizeT elementSize, SizeT numElements, byte*& outPtr);
    /// update the pushed transform
    void ApplyTransform();

    CoreGraphics::ShaderId shader;
    CoreGraphics::ShaderProgramId program;
    CoreGraphics::PipelineId pipeline;
    CoreGraphics::VertexLayoutId vertexLayout;
    CoreGraphics::ResourceTableId resourceTable;

    Util::FixedArray<FrameBuffers> frames;

    // per frame recording state
    CoreGraphics::CmdBufferId cmdBuf;
    Math::rectangle<int> viewport;
    IndexT bufferIndex;
    SizeT vertexOffset;
    SizeT indexOffset;
    bool scissorEnabled;
    Math::rectangle<int> scissor;
    Math::mat4 projection;
    Math::mat4 transform;
    bool hasTransform;
};

} // namespace RmlUi
