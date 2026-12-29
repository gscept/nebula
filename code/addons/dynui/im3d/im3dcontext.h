#pragma once
//------------------------------------------------------------------------------
/**
    @class Im3dContext

    The Im3d renderer. It answers the debug draw interface (Debug::) with Im3d shapes, and it owns
    what only a renderer has: the canvas the shapes go on, the grid, and the gizmos the editor grabs.

    Filling in the interface happens when the context is created and it is taken back when the
    context is discarded, so the code that asks for a shape never has to know this renderer exists.

    @copyright
    (C) 2018-2020 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------

#include "coregraphics/buffer.h"
#include "debug/debugdraw.h"
#include "graphics/graphicscontext.h"
#include "input/inputevent.h"
#include "math/bbox.h"
#include "math/line.h"

namespace Im3d
{
// The draw flags are the debug draw interface's. These names are what code that already asks for
// shapes writes with, and they are the same numbers.
static const uint32_t CheckDepth = Debug::DrawFlag_CheckDepth;
static const uint32_t AlwaysOnTop = Debug::DrawFlag_AlwaysOnTop;
static const uint32_t Wireframe = Debug::DrawFlag_Wireframe;
static const uint32_t Solid = Debug::DrawFlag_Solid;

class Im3dContext : public Graphics::GraphicsContext
{
    __DeclarePluginContext();
public:
    /// constructor
    Im3dContext();
    /// destructor
    virtual ~Im3dContext();

    static void Create();
    static void Discard();

    // A shape is asked for with the debug draw interface (Debug::DrawPoint and the rest), which this
    // context fills in. The grid, the gizmo size and the canvas are what the renderer owns, so they
    // are asked for here.

    /// called before frame
    static void OnPrepareView(const Graphics::ViewId view, const Graphics::FrameContext& ctx);
    /// draw the shapes into the editor's view instead of the game's, before the editor's frame script
    /// sets up its pipelines. The app data is prepared for this view only, because the draw list is
    /// finished once per frame. An invalid view draws no shapes
    static void SetView(const Graphics::ViewId view);
    /// called when rendering a frame batch
    static void Render(const CoreGraphics::CmdBufferId cmdBuf, const IndexT frameIndex);
           
    /// handle event
    static bool HandleInput(const Input::InputEvent& event);

    ///
    static void SetGridStatus(bool enable);
    ///
    static bool GetGridStatus();
    ///
    static void SetGridSize(float cellSize, int cellCount);
    ///
    static void GetGridSize(float& cellSize, int& cellCount);
    ///
    static void SetGridColor(Math::vec4 const& color);
    ///
    static const Math::vec4& GetGridColor();
    ///
    static void SetGridOffset(Math::vec2 const& offset);
    ///
    static Math::vec2 const& GetGridOffset();
    /// configure size and thickness of gizmos
    static void SetGizmoSize(int size, int width);

    /// configure size and thickness of gizmos
    static void GetGizmoSize(int& size, int& width);
    ///
    static void SetViewportRect(Math::vec2 const& viewPortPosition, Math::vec2 const& viewPortSize);
};


} // namespace Im3d
