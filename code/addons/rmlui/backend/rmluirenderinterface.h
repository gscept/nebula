#pragma once
//------------------------------------------------------------------------------
/**
    @class RmlUi::RmlUiRenderInterface

    Implements the RmlUi render interface on top of CoreGraphics, modelled on
    RmlUi's GL3 reference renderer.

    RmlUi renders into its own offscreen targets in the StaticUI subgraph,
    outside of any frame script pass, so the renderer can switch targets for
    layers and filters. Every target shares one stencil buffer, which holds
    the clip masks. The result is composited onto the color buffer in the
    StaticUI To Backbuffer subgraph (Present).

    The targets are unorm RGBA8 and all blending happens with premultiplied
    alpha in sRGB space, which is what RmlUi's reference renderers do. Present
    converts to linear for the sRGB color buffer.

    Supported: geometry, textures, scissor, transforms, clip masks, layers,
    filters (opacity, blur, drop-shadow, color matrices, mask-image), gradient
    shaders and render-to-texture (box-shadow).

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include <RmlUi/Core/RenderInterface.h>
#include "coregraphics/buffer.h"
#include "coregraphics/texture.h"
#include "coregraphics/textureview.h"
#include "coregraphics/pass.h"
#include "coregraphics/commandbuffer.h"
#include "coregraphics/pipeline.h"
#include "coregraphics/vertexlayout.h"
#include "coregraphics/resourcetable.h"
#include "math/mat4.h"
#include "math/rectangle.h"
#include "util/fixedarray.h"
#include "util/dictionary.h"
#include "util/string.h"

namespace Rmlui
{
struct RmlUiDraw;
}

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
    /// (re)create the present pipeline for the frame script pass the UI is composited in
    void CreatePresentPipeline(const CoreGraphics::RenderPassId pass);

    /// start rendering a frame into the UI targets, called outside of any pass
    void BeginFrame(const CoreGraphics::CmdBufferId frameCmdBuf, const Math::rectangle<int>& viewport, const IndexT frameBufferIndex);
    /// finish rendering the frame, leaves the UI readable
    void EndFrame();
    /// composite the UI onto the current pass, called inside the frame script pass
    void Present(const CoreGraphics::CmdBufferId cmdBuf, const Math::rectangle<int>& viewport);

    /// Rml::RenderInterface
    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices) override;
    void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation, Rml::TextureHandle texture) override;
    void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override;

    Rml::TextureHandle LoadTexture(Rml::Vector2i& textureDimensions, const Rml::String& source) override;
    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i sourceDimensions) override;
    void ReleaseTexture(Rml::TextureHandle texture) override;

    void EnableScissorRegion(bool enable) override;
    void SetScissorRegion(Rml::Rectanglei region) override;

    void EnableClipMask(bool enable) override;
    void RenderToClipMask(Rml::ClipMaskOperation operation, Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation) override;

    void SetTransform(const Rml::Matrix4f* transform) override;

    Rml::LayerHandle PushLayer() override;
    void CompositeLayers(Rml::LayerHandle source, Rml::LayerHandle destination, Rml::BlendMode blendMode, Rml::Span<const Rml::CompiledFilterHandle> filters) override;
    void PopLayer() override;

    Rml::TextureHandle SaveLayerAsTexture() override;
    Rml::CompiledFilterHandle SaveLayerAsMaskImage() override;

    Rml::CompiledFilterHandle CompileFilter(const Rml::String& name, const Rml::Dictionary& parameters) override;
    void ReleaseFilter(Rml::CompiledFilterHandle filter) override;

    Rml::CompiledShaderHandle CompileShader(const Rml::String& name, const Rml::Dictionary& parameters) override;
    void RenderShader(Rml::CompiledShaderHandle shader, Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation, Rml::TextureHandle texture) override;
    void ReleaseShader(Rml::CompiledShaderHandle shader) override;

    /// set the pixels of an image the application draws, shown by sources of the form image:name
    void SetImage(const Util::String& name, SizeT width, SizeT height, const void* premultipliedRGBA);

private:
    enum Program
    {
        Program_Draw,
        Program_DrawClip,
        Program_Gradient,
        Program_GradientClip,
        Program_ClipReplace,
        Program_ClipIncrement,
        Program_CopyReplace,
        Program_CopyBlend,
        Program_CopyBlendClip,
        Program_ColorMatrix,
        Program_BlendMask,
        Program_Blur,
        Program_DropShadow,

        Program_NumPrograms
    };

    struct Geometry
    {
        Util::Array<Rml::Vertex> vertices;
        Util::Array<int> indices;
    };

    /// an image the application draws (SetImage), it can change size and contents at any time
    struct Image
    {
        CoreGraphics::TextureId texture = CoreGraphics::InvalidTextureId;
        SizeT width = 0;
        SizeT height = 0;
    };

    struct Texture
    {
        CoreGraphics::TextureId texture;
        /// created by the renderer (otherwise a resource)
        bool owned;
        /// sampled as linear with straight alpha (sRGB format resources)
        bool linear;
        /// an application image, its texture is looked up when drawn
        Image* image = nullptr;
    };

    struct RenderTarget
    {
        CoreGraphics::TextureId texture = CoreGraphics::InvalidTextureId;
        CoreGraphics::TextureViewId view = CoreGraphics::InvalidTextureViewId;
        CoreGraphics::PassId clearPass = CoreGraphics::InvalidPassId;
        CoreGraphics::PassId loadPass = CoreGraphics::InvalidPassId;
        /// the stage the texture was last used in, decides its layout
        CoreGraphics::PipelineStage stage = CoreGraphics::PipelineStage::AllShadersRead;
    };

    struct FrameBuffers
    {
        CoreGraphics::BufferId vbo = CoreGraphics::InvalidBufferId;
        CoreGraphics::BufferId ibo = CoreGraphics::InvalidBufferId;
        CoreGraphics::BufferId draws = CoreGraphics::InvalidBufferId;
        CoreGraphics::ResourceTableId table = CoreGraphics::InvalidResourceTableId;
        byte* vertexPtr = nullptr;
        byte* indexPtr = nullptr;
        Rmlui::RmlUiDraw* drawPtr = nullptr;
        SizeT vertexCapacity = 0;
        SizeT indexCapacity = 0;
    };

    struct DrawParams
    {
        Program program = Program_Draw;
        CoreGraphics::TextureId texture = CoreGraphics::InvalidTextureId;
        CoreGraphics::TextureId mask = CoreGraphics::InvalidTextureId;
        uint drawIndex = 0;
        uint flags = 0;
        bool identityTransform = false;
    };

    /// create a render target of the current size, with the shared stencil attached
    void CreateTarget(RenderTarget& target, const char* name);
    /// destroy a render target
    void DestroyTarget(RenderTarget& target);
    /// destroy all size dependent resources
    void DestroyTargets();

    /// move a target to a stage, ends the active pass if a barrier is needed
    void Transition(RenderTarget& target, CoreGraphics::PipelineStage stage);
    /// make the target the active render target, clearing it if asked
    void BindTarget(RenderTarget& target, bool clear);
    /// end the active pass, if any
    void EndActivePass();
    /// bind the top layer if no other target is active
    void EnsureTopLayer();
    /// copy a whole target to another
    void CopyTarget(RenderTarget& from, RenderTarget& to);

    /// apply the scissor to the active pass
    void ApplyScissor();
    /// write per-draw data, returns its index
    uint AllocDraw(const Rmlui::RmlUiDraw& draw);
    /// stream geometry and draw it into the active target
    void Draw(const Rml::Vertex* vertices, SizeT numVertices, const int* indices, SizeT numIndices, Rml::Vector2f translation, const DrawParams& params);
    /// draw a quad covering the target, sampling the given uv range
    void DrawFullscreen(const DrawParams& params, Rml::Vector2f uvOffset = Rml::Vector2f(0.0f), Rml::Vector2f uvScale = Rml::Vector2f(1.0f));
    /// set the stencil reference for the next draws
    void SetStencil(uint reference);

    /// gaussian blur, sourceDestination keeps the result
    void RenderBlur(float sigma, RenderTarget& sourceDestination, RenderTarget& temp, const Rml::Rectanglei window);
    /// the active scissor, or the whole target
    Rml::Rectanglei GetScissorOrTarget() const;

    /// grow the current frame buffers to hold at least this many vertices and indices
    void EnsureCapacity(SizeT numVertices, SizeT numIndices);
    /// create a buffer and map it
    static CoreGraphics::BufferId CreateStreamBuffer(const char* name, CoreGraphics::BufferUsage usage, SizeT elementSize, SizeT numElements, byte*& outPtr);

    CoreGraphics::ShaderId shader;
    CoreGraphics::ShaderProgramId programs[Program_NumPrograms];
    CoreGraphics::ShaderProgramId presentProgram;
    CoreGraphics::PipelineId presentPipeline;
    /// the application images by name, they live until Discard
    Util::Dictionary<Util::String, Image*> images;
    CoreGraphics::VertexLayoutId vertexLayout;
    Util::FixedArray<FrameBuffers> frames;

    // size dependent targets
    SizeT width, height;
    CoreGraphics::TextureId stencil;
    CoreGraphics::PipelineStage stencilStage;
    Util::Array<RenderTarget*> layers;
    SizeT numLayers;
    /// primary, secondary, tertiary and blend mask
    RenderTarget postprocess[4];

    // per frame recording state
    CoreGraphics::CmdBufferId cmdBuf;
    IndexT bufferIndex;
    SizeT vertexOffset;
    SizeT indexOffset;
    SizeT drawCount;
    bool frameActive;
    RenderTarget* activeTarget;
    Program activeProgram;
    bool scissorEnabled;
    Rml::Rectanglei scissor;
    bool clipMaskEnabled;
    uint stencilTestValue;
    Math::mat4 projection;
    Math::mat4 transform;

    // fullscreen quad for present, written at the end of the frame
    SizeT presentVertexOffset;
    SizeT presentIndexOffset;
    bool presentReady;
};

} // namespace RmlUi
