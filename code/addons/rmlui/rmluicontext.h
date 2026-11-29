#pragma once
//------------------------------------------------------------------------------
/**
    @class RmlUi::RmlUiContext

    Graphics context plugin for RmlUi (https://github.com/mikke89/RmlUi), an
    HTML/CSS style UI library and the successor of libRocket.

    Owns the RmlUi core, a single Rml::Context the size of the main window,
    and renders it in the StaticUI To Backbuffer subgraph of the default frame
    script.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "graphics/graphicscontext.h"
#include "input/inputevent.h"
#include "util/string.h"

namespace Rml
{
class Context;
class ElementDocument;
}

namespace RmlUi
{

class RmlUiContext : public Graphics::GraphicsContext
{
    __DeclarePluginContext();

public:
    /// constructor
    RmlUiContext();
    /// destructor
    virtual ~RmlUiContext();

    /// create context, initializes RmlUi
    static void Create();
    /// discard context, shuts RmlUi down
    static void Discard();
    /// update the RmlUi context, call before logic each frame
    static void FrameUpdate(const Graphics::FrameContext& ctx);

    /// load a font face (ttf, otf...), fallback faces are used for glyphs missing from other faces
    static bool LoadFontFace(const Util::String& path, bool fallback = false);
    /// load a document (rml) into the context, it is hidden until Show() is called on it
    static Rml::ElementDocument* LoadDocument(const Util::String& path);
    /// close a document, does nothing once the context is discarded (RmlUi has destroyed all documents then)
    static void CloseDocument(Rml::ElementDocument* document);
    /// get the RmlUi context, for data models, events and direct element access
    static Rml::Context* GetContext();

    /// show or hide the RmlUi visual debugger
    static void SetDebuggerVisible(bool visible);
    /// check if the debugger is visible
    static bool IsDebuggerVisible();

    /// forward an input event, returns true if the UI consumed it
    static bool ProcessInput(const Input::InputEvent& inputEvent);

private:
    /// record the UI draws into the subgraph command buffer
    static void Render(const CoreGraphics::CmdBufferId cmdBuf, const Math::rectangle<int>& viewport, const IndexT frame, const IndexT bufferIndex);
    /// called if the window size has changed
    static void OnViewportResized(const uint framescriptHash, SizeT width, SizeT height);
};

} // namespace RmlUi
