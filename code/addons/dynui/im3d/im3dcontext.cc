//------------------------------------------------------------------------------
//  im3dcontext.cc
//  (C) 2018-2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "render/stdneb.h"
#include "im3dcontext.h"
#include "im3d.h"
#include "graphics/graphicsserver.h"
#include "math/rectangle.h"
#include "util/bit.h"
#include "coregraphics/shaderserver.h"
#include "coregraphics/displaydevice.h"
#include "coregraphics/pipeline.h"
#include "coregraphics/shader.h"
#include "graphics/graphicsserver.h"
#include "graphics/view.h"
#include "graphics/cameracontext.h"
#include "input/inputserver.h"
#include "input/mouse.h"
#include "input/keyboard.h"
#include "frame/framesubgraph.h"
#include "frame/framecode.h"
#include "imgui.h"

#include "frame/default.h"
#if WITH_NEBULA_EDITOR
#include "frame/editorview.h"
#endif

using namespace Math;
using namespace CoreGraphics;
using namespace Graphics;
using namespace Base;
using namespace Input;

namespace Im3d
{


struct Im3dState
{
    CoreGraphics::ShaderId im3dShader;
    CoreGraphics::ShaderProgramId lines;
    CoreGraphics::ShaderProgramId depthLines;
    CoreGraphics::ShaderProgramId points;
    CoreGraphics::ShaderProgramId triangles;
    CoreGraphics::ShaderProgramId depthTriangles;

    CoreGraphics::PipelineId linesPipeline;
    CoreGraphics::PipelineId depthLinesPipeline;
    CoreGraphics::PipelineId pointsPipeline;
    CoreGraphics::PipelineId trianglesPipeline;
    CoreGraphics::PipelineId depthTrianglesPipeline;

    CoreGraphics::BufferId vbo;     
    CoreGraphics::VertexLayoutId vlo;
    bool renderGrid = false;
    int gridSize = 20;
    float cellSize = 1.0f;
    Math::vec4 gridColor{ 1.0f,1.0f,1.0f,0.3f };
    Math::vec2 gridOffset{ 0, 0 };
    Im3d::Id depthLayerId;
    byte* vertexPtr;
    Math::vec2 viewPortPosition{ 0.0f, 0.0f };
    Math::vec2 viewPortSize{ 1.0f, 1.0f };

    /// the view the shapes are drawn into
    Graphics::ViewId view;
};
static Im3dState imState;

__ImplementPluginContext(Im3dContext);

namespace
{
//------------------------------------------------------------------------------
/**
*/
void
DebugDrawPoint(const Math::vec3& position, const Math::vec4& color, float size, uint32_t flags)
{
    if ((flags & Debug::DrawFlag_CheckDepth) != 0) Im3d::PushLayerId(imState.depthLayerId);
    Im3d::DrawPoint(Im3d::Vec3(position), size, Im3d::Color(Im3d::Vec4(color)));
    if ((flags & Debug::DrawFlag_CheckDepth) != 0) Im3d::PopLayerId();
}

//------------------------------------------------------------------------------
/**
*/
void
DebugDrawLine(const Math::vec3& from, const Math::vec3& to, const Math::vec4& color0, const Math::vec4& color1, float width, uint32_t flags)
{
    if ((flags & Debug::DrawFlag_CheckDepth) != 0) Im3d::PushLayerId(imState.depthLayerId);
    // the width is set per vertex in Im3d, and for a line vertex it is the line's width
    Im3d::BeginLines();
    Im3d::Vertex(Im3d::Vec3(from), width, Im3d::Color(Im3d::Vec4(color0)));
    Im3d::Vertex(Im3d::Vec3(to), width, Im3d::Color(Im3d::Vec4(color1)));
    Im3d::End();
    if ((flags & Debug::DrawFlag_CheckDepth) != 0) Im3d::PopLayerId();
}

//------------------------------------------------------------------------------
/**
*/
void
DebugDrawTriangle(const Math::vec3& a, const Math::vec3& b, const Math::vec3& c, const Math::vec4& colorA, const Math::vec4& colorB, const Math::vec4& colorC, uint32_t flags)
{
    if ((flags & Debug::DrawFlag_CheckDepth) != 0) Im3d::PushLayerId(imState.depthLayerId);
    Im3d::BeginTriangles();
    Im3d::Vertex(Im3d::Vec3(a), Im3d::Color(Im3d::Vec4(colorA)));
    Im3d::Vertex(Im3d::Vec3(b), Im3d::Color(Im3d::Vec4(colorB)));
    Im3d::Vertex(Im3d::Vec3(c), Im3d::Color(Im3d::Vec4(colorC)));
    Im3d::End();
    if ((flags & Debug::DrawFlag_CheckDepth) != 0) Im3d::PopLayerId();
}

//------------------------------------------------------------------------------
/**
*/
void
DebugDrawText(const Math::vec3& position, const char* text, float size, const Math::vec4& color, uint32_t flags)
{
    if ((flags & Debug::DrawFlag_CheckDepth) != 0) Im3d::PushLayerId(imState.depthLayerId);
    Im3d::Text(Im3d::Vec3(position), size, Im3d::Color(Im3d::Vec4(color)), Im3d::TextFlags::TextFlags_Default, "%s", text);
    if ((flags & Debug::DrawFlag_CheckDepth) != 0) Im3d::PopLayerId();
}

} // namespace

//------------------------------------------------------------------------------
/**
*/
static void
RegisterDebugDraw()
{
    Debug::DrawBackend backend;
    backend.Point = &DebugDrawPoint;
    backend.Line = &DebugDrawLine;
    backend.Triangle = &DebugDrawTriangle;
    backend.Text = &DebugDrawText;
    Debug::SetDrawBackend(backend);
}

//------------------------------------------------------------------------------
/**
*/
Im3dContext::Im3dContext()
{
    //empty;
}

//------------------------------------------------------------------------------
/**
*/
Im3dContext::~Im3dContext()
{
    //empty
}

//------------------------------------------------------------------------------
/**
    The shapes for the view that draws them. Im3d's draw list is finished inside, so this runs once
    per frame. While the view is off, the game's script drops the shapes so they don't pile up
*/
static void
DrawShapes(const CoreGraphics::CmdBufferId cmdBuf, const CoreGraphics::QueueType queue, const Math::rectangle<int>& viewport, const IndexT frame, const IndexT bufferIndex)
{
    if (Graphics::GraphicsServer::Instance()->GetCurrentView() == imState.view)
    {
        Im3d::Im3dContext::Render(cmdBuf, frame);
    }
    else if (imState.view == Graphics::InvalidViewId || !Graphics::ViewIsEnabled(imState.view))
    {
        Im3d::EndFrame();
        Im3d::NewFrame();
    }
}

//------------------------------------------------------------------------------
/**
*/
static void
CreatePipelines(const CoreGraphics::RenderPassId pass)
{
    if (imState.linesPipeline != CoreGraphics::InvalidPipelineId)
        CoreGraphics::DestroyGraphicsPipeline(imState.linesPipeline);
    imState.linesPipeline = CoreGraphics::CreateGraphicsPipeline({ imState.lines, CoreGraphics::InvalidPassId, 0, pass, CoreGraphics::InputAssemblyKey{ CoreGraphics::PrimitiveTopology::LineList, false } });

    if (imState.depthLinesPipeline != CoreGraphics::InvalidPipelineId)
        CoreGraphics::DestroyGraphicsPipeline(imState.depthLinesPipeline);
    imState.depthLinesPipeline = CoreGraphics::CreateGraphicsPipeline({ imState.depthLines, CoreGraphics::InvalidPassId, 0, pass, CoreGraphics::InputAssemblyKey{ CoreGraphics::PrimitiveTopology::LineList, false } });

    if (imState.trianglesPipeline != CoreGraphics::InvalidPipelineId)
        CoreGraphics::DestroyGraphicsPipeline(imState.trianglesPipeline);
    imState.trianglesPipeline = CoreGraphics::CreateGraphicsPipeline({ imState.triangles, CoreGraphics::InvalidPassId, 0, pass, CoreGraphics::InputAssemblyKey{ CoreGraphics::PrimitiveTopology::TriangleList, false } });

    if (imState.depthTrianglesPipeline != CoreGraphics::InvalidPipelineId)
        CoreGraphics::DestroyGraphicsPipeline(imState.depthTrianglesPipeline);
    imState.depthTrianglesPipeline = CoreGraphics::CreateGraphicsPipeline({ imState.depthTriangles, CoreGraphics::InvalidPassId, 0, pass, CoreGraphics::InputAssemblyKey{ CoreGraphics::PrimitiveTopology::TriangleList, false } });

    if (imState.pointsPipeline != CoreGraphics::InvalidPipelineId)
        CoreGraphics::DestroyGraphicsPipeline(imState.pointsPipeline);
    imState.pointsPipeline = CoreGraphics::CreateGraphicsPipeline({ imState.points, CoreGraphics::InvalidPassId, 0, pass, CoreGraphics::InputAssemblyKey{ CoreGraphics::PrimitiveTopology::PointList, false } });
}

//------------------------------------------------------------------------------
/**
*/
void
Im3dContext::Create()
{
    Graphics::GraphicsServer::Instance()->RegisterGraphicsContext(&__bundle, &__state);

    // allocate im3d shader
    imState.im3dShader = CoreGraphics::ShaderGet("shd:im3d/shaders/im3d.gplb");
    imState.lines = CoreGraphics::ShaderGetProgram(imState.im3dShader, CoreGraphics::ShaderFeatureMask("Static|Lines"));
    imState.depthLines = CoreGraphics::ShaderGetProgram(imState.im3dShader, CoreGraphics::ShaderFeatureMask("StaticDepth|Lines"));
    imState.points = CoreGraphics::ShaderGetProgram(imState.im3dShader, CoreGraphics::ShaderFeatureMask("Static|Points"));
    imState.triangles = CoreGraphics::ShaderGetProgram(imState.im3dShader, CoreGraphics::ShaderFeatureMask("Static|Triangles"));
    imState.depthTriangles = CoreGraphics::ShaderGetProgram(imState.im3dShader, CoreGraphics::ShaderFeatureMask("StaticDepth|Triangles"));
    
    imState.depthLayerId = Im3d::MakeId("depthEnabled");
    // create vertex buffer
    Util::Array<CoreGraphics::VertexComponent> components;
    components.Append(VertexComponent(0, VertexComponent::Float4, 0));
    components.Append(VertexComponent(1, VertexComponent::UByte4N, 0));
    imState.vlo = CreateVertexLayout({ .name = "Im3D"_atm, .comps = components });

    CoreGraphics::BufferCreateInfo vboInfo;
    vboInfo.name = "Im3D VBO"_atm;
    vboInfo.size = 100000 * 3;
    vboInfo.elementSize = CoreGraphics::VertexLayoutGetSize(imState.vlo);
    vboInfo.mode = CoreGraphics::HostCached;
    vboInfo.usageFlags = CoreGraphics::BufferUsage::Vertex;
    vboInfo.data = nullptr;
    vboInfo.dataSize = 0;
    imState.vbo = CoreGraphics::CreateBuffer(vboInfo);

    // map buffer
    imState.vertexPtr = (byte*)CoreGraphics::BufferMap(imState.vbo);

    // The shapes are drawn by the game's view, until the editor's canvas takes them with SetView
    imState.view = Graphics::GraphicsServer::Instance()->GetView("mainview");
    FrameScript_default::RegisterSubgraph_Im3D_Render(DrawShapes);
    FrameScript_default::RegisterSubgraphPipelines_Im3D_Render(CreatePipelines);
    Im3d::NewFrame();

    RegisterDebugDraw();
}

//------------------------------------------------------------------------------
/**
*/
void
Im3dContext::Discard()
{
    Debug::ClearDrawBackend();

    CoreGraphics::BufferUnmap(imState.vbo);

    CoreGraphics::DestroyBuffer(imState.vbo);
    imState.vertexPtr = nullptr;
}

//------------------------------------------------------------------------------
/**
    The pipelines belong to the pass of one script, so the game's script stops making them
*/
void
Im3dContext::SetView(const Graphics::ViewId view)
{
    imState.view = view;
#if WITH_NEBULA_EDITOR
    FrameScript_default::RegisterSubgraphPipelines_Im3D_Render([](const CoreGraphics::RenderPassId pass) {});
    FrameScript_editorview::RegisterSubgraph_Im3D_Render(DrawShapes);
    FrameScript_editorview::RegisterSubgraphPipelines_Im3D_Render(CreatePipelines);
#endif
}


//------------------------------------------------------------------------------
/**
*/
void
Im3dContext::OnPrepareView(const Graphics::ViewId view, const Graphics::FrameContext& ctx)
{
    AppData& ad = GetAppData();

    if (view != imState.view)
        return;

    const Math::rectangle<int>& viewport = ViewGetViewport(view);

    ad.m_deltaTime = ctx.frameTime;
    ad.m_viewportSize = Vec2((float)viewport.width(), (float)viewport.height());
    
    Graphics::GraphicsEntityId cam = ViewGetCamera(view);
    Math::mat4 transform = inverse(CameraContext::GetView(cam));
    ad.m_viewOrigin = xyz(transform.position());
    ad.m_viewDirection = -xyz(transform.z_axis());
    ad.m_worldUp = Vec3(0.0f, 1.0f, 0.0f);
    ad.m_projOrtho = false;

    auto const& settings = CameraContext::GetSettings(cam);
    // m_projScaleY controls how gizmos are scaled in world space to maintain a constant screen height
    ad.m_projScaleY = tanf(settings.GetFov() * 0.5f) * 2.0f; // or vertical fov for a perspective projection
    
    auto const& mouse = Input::InputServer::Instance()->GetDefaultMouse();
    
    // window origin is top-left, ndc is bottom-left
    Math::vec2 mousePos = Math::vec2::divide(mouse->GetPixelPosition() - imState.viewPortPosition, imState.viewPortSize);
    
    mousePos *= 2.0f;
    mousePos -= Math::vec2(1.0f, 1.0f);
    mousePos.y = -mousePos.y;
        
    Vec3 rayOrigin, rayDirection;
    
    auto const& proj = CameraContext::GetProjection(cam);
    auto const& viewProj = CameraContext::GetViewProjection(cam);
    rayOrigin = ad.m_viewOrigin;
    Math::vec4 rayDir(mousePos.x / proj.row0().x, mousePos.y / proj.row1().y, -1.0f, 0.0f);
    rayDir = normalize(rayDir);    
    rayDirection = xyz(transform * rayDir);
    
    ad.m_cursorRayOrigin = rayOrigin;
    ad.m_cursorRayDirection = rayDirection;

    // Set cull frustum planes. This is only required if IM3D_CULL_GIZMOS or IM3D_CULL_PRIMTIIVES is enable via
    // im3d_config.h, or if any of the IsVisible() functions are called.
    ad.setCullFrustum(viewProj, true);

    // Fill the key state array; using GetAsyncKeyState here but this could equally well be done via the window proc.
    // All key states have an equivalent (and more descriptive) 'Action_' enum.

    const Ptr<Input::Keyboard>& keyboard = Input::InputServer::Instance()->GetDefaultKeyboard();    

    ad.m_keyDown[Im3d::Mouse_Left/*Im3d::Action_Select*/] = mouse->ButtonPressed(Input::MouseButton::LeftButton);
    
    // The following key states control which gizmo to use for the generic Gizmo() function. Here using the left ctrl
    // key as an additional predicate.
    bool ctrlDown = keyboard->KeyPressed(Input::Key::LeftControl) || keyboard->KeyPressed(Input::Key::RightControl);
    ad.m_keyDown[Im3d::Key_L/*Action_GizmoLocal*/] = ctrlDown && keyboard->KeyPressed(Input::Key::L);
    ad.m_keyDown[Im3d::Key_T/*Action_GizmoTranslation*/] = ctrlDown && keyboard->KeyPressed(Input::Key::W);
    ad.m_keyDown[Im3d::Key_R/*Action_GizmoRotation*/] = ctrlDown && keyboard->KeyPressed(Input::Key::E);
    ad.m_keyDown[Im3d::Key_S/*Action_GizmoScale*/] = ctrlDown && keyboard->KeyPressed(Input::Key::R);

    // FIXME make these configurable
    // Enable gizmo snapping by setting the translation/rotation/scale increments to be > 0
    ad.m_snapTranslation = ctrlDown ? 0.5f : 0.0f;
    ad.m_snapRotation = ctrlDown ? Math::deg2rad(30.0f) : 0.0f;
    ad.m_snapScale = ctrlDown ? 0.5f : 0.0f;
}

//------------------------------------------------------------------------------
/**
*/
template<typename filterFunc>
static inline void
CollectByFilter(const CoreGraphics::CmdBufferId cmdBuf, const PipelineId pipeline, PrimitiveTopology::Code topology, IndexT &vertexBufferOffset, IndexT & vertexCount, filterFunc && filter)
{
    CoreGraphics::CmdSetGraphicsPipeline(cmdBuf, pipeline);

    // setup input buffers
    CoreGraphics::CmdSetPrimitiveTopology(cmdBuf, topology);
    CoreGraphics::CmdSetVertexLayout(cmdBuf, imState.vlo);
    CoreGraphics::CmdSetVertexBuffer(cmdBuf, 0, imState.vbo, 0);

    for (uint32_t i = 0, n = Im3d::GetDrawListCount(); i < n; ++i)
    {
        auto& drawList = Im3d::GetDrawLists()[i];
        if (filter(drawList))
        {

            const unsigned char* vertexBuffer = (unsigned char*)drawList.m_vertexData;
            const SizeT vertexBufferSize = drawList.m_vertexCount * sizeof(Im3d::VertexData);
            Memory::Copy(vertexBuffer, imState.vertexPtr + vertexBufferOffset, vertexBufferSize);

            CoreGraphics::PrimitiveGroup primitive;
            primitive.SetNumIndices(0);
            primitive.SetBaseIndex(0);
            primitive.SetNumVertices(drawList.m_vertexCount);
            primitive.SetBaseVertex(vertexCount);
            CoreGraphics::CmdDraw(cmdBuf, primitive);

            vertexBufferOffset += vertexBufferSize;
            vertexCount += drawList.m_vertexCount;
        }
    }    
}

//------------------------------------------------------------------------------
/**
*/
void
Im3dContext::Render(const CoreGraphics::CmdBufferId cmdBuf, const IndexT frameIndex)
{
    if (imState.renderGrid)
    {
        int gridSize = imState.gridSize;            
        float cellSize = imState.cellSize;            
        Im3d::SetSize(1.0f);
        Im3d::PushLayerId(imState.depthLayerId);            
        Im3d::BeginLines();
        Im3d::Color col(imState.gridColor.x, imState.gridColor.y,imState.gridColor.z,imState.gridColor.w);
        for (int x = -gridSize; x <= gridSize; ++x) {
            Im3d::Vertex(-gridSize * cellSize + imState.gridOffset.x, 0.0f, (float)x * cellSize + imState.gridOffset.y, col);
            Im3d::Vertex(gridSize * cellSize + imState.gridOffset.x, 0.0f, (float)x * cellSize + imState.gridOffset.y, col);
        }
        for (int z = -gridSize; z <= gridSize; ++z) {
            Im3d::Vertex((float)z * cellSize + imState.gridOffset.x, 0.0f, -gridSize * cellSize + imState.gridOffset.y, col);
            Im3d::Vertex((float)z * cellSize + imState.gridOffset.x, 0.0f, gridSize* cellSize + imState.gridOffset.y, col);
        }
        Im3d::End();
        Im3d::PopLayerId();
    }
    Im3d::EndFrame();

    // setup device
    IndexT vertexCount = 0;
    IndexT vertexBufferOffset = 0;
    // collect draws and loop a couple of times instead

    N_CMD_SCOPE(cmdBuf, NEBULA_MARKER_GRAPHICS, "Im3d");

    CollectByFilter(cmdBuf, imState.pointsPipeline, CoreGraphics::PrimitiveTopology::PointList, vertexBufferOffset, vertexCount,
        [](Im3d::DrawList const& l) { return l.m_primType == Im3d::DrawPrimitive_Points; });
        
    CollectByFilter(cmdBuf, imState.trianglesPipeline, CoreGraphics::PrimitiveTopology::TriangleList, vertexBufferOffset, vertexCount,
        [](Im3d::DrawList const& l) { return l.m_primType == Im3d::DrawPrimitive_Triangles && l.m_layerId != imState.depthLayerId; });
        
    CollectByFilter(cmdBuf, imState.linesPipeline, CoreGraphics::PrimitiveTopology::LineList, vertexBufferOffset, vertexCount,
        [](Im3d::DrawList const& l) { return l.m_primType == Im3d::DrawPrimitive_Lines && l.m_layerId != imState.depthLayerId; });     

    CollectByFilter(cmdBuf, imState.depthLinesPipeline, CoreGraphics::PrimitiveTopology::LineList, vertexBufferOffset, vertexCount,
        [](Im3d::DrawList const& l) { return l.m_primType == Im3d::DrawPrimitive_Lines && l.m_layerId == imState.depthLayerId; });
        
    //CollectByFilter(imState.depthTriangles, CoreGraphics::PrimitiveTopology::TriangleList, vertexBufferOffset, vertexCount,
    CollectByFilter(cmdBuf, imState.depthTrianglesPipeline, CoreGraphics::PrimitiveTopology::TriangleList, vertexBufferOffset, vertexCount,
        [](Im3d::DrawList const& l) { return l.m_primType == Im3d::DrawPrimitive_Triangles && l.m_layerId == imState.depthLayerId; });

    CoreGraphics::BufferFlush(imState.vbo);
    Im3d::NewFrame();
}

//------------------------------------------------------------------------------
/**
*/
bool 
Im3dContext::HandleInput(const Input::InputEvent& event)
{
    auto const& evType = event.GetType();
    auto& ctx = Im3d::GetContext();
    if (evType == InputEvent::MouseButtonDown)
    {
        if (ctx.m_hotId > 0)
        {
            return true;
        }
    }
    return false;
}

//------------------------------------------------------------------------------
/**
*/
void
Im3dContext::SetGridStatus(bool enable)
{
    imState.renderGrid = enable;
}

//------------------------------------------------------------------------------
/**
*/
bool
Im3dContext::GetGridStatus()
{
    return imState.renderGrid;
}

//------------------------------------------------------------------------------
/**
*/
void
Im3dContext::SetGridSize(float cellSize, int cellCount)
{
    imState.cellSize = cellSize;
    imState.gridSize = cellCount;
}

//------------------------------------------------------------------------------
/**
*/
void
Im3dContext::GetGridSize(float& cellSize, int& cellCount)
{
    cellSize = imState.cellSize;
    cellCount = imState.gridSize;
}

//------------------------------------------------------------------------------
/**
*/
void
Im3dContext::SetGridColor(Math::vec4 const & color)
{
    imState.gridColor = color;
}

//------------------------------------------------------------------------------
/**
*/
Math::vec4 const&
Im3dContext::GetGridColor()
{
    return imState.gridColor;
}

//------------------------------------------------------------------------------
/**
*/
void
Im3dContext::SetGridOffset(Math::vec2 const& offset)
{
    imState.gridOffset = offset;
}

//------------------------------------------------------------------------------
/**
*/
Math::vec2 const&
Im3dContext::GetGridOffset()
{
    return imState.gridOffset;
}

//------------------------------------------------------------------------------
/**
*/
void
Im3dContext::SetGizmoSize(int size, int width)
{
    auto& ctx = GetContext();

    ctx.m_gizmoHeightPixels = size;
    ctx.m_gizmoSizePixels = width;
}

//------------------------------------------------------------------------------
/**
*/
void
Im3dContext::GetGizmoSize(int& size, int& width)
{
    auto& ctx = GetContext();

    size = ctx.m_gizmoHeightPixels;
    width = ctx.m_gizmoSizePixels;
}

//------------------------------------------------------------------------------
/**
*/
void
Im3dContext::SetViewportRect(Math::vec2 const& viewPortPosition, Math::vec2 const& viewPortSize)
{
    imState.viewPortPosition = viewPortPosition;
    imState.viewPortSize = viewPortSize;
}

} // namespace Im3d
