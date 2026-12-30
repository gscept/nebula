#pragma once
//------------------------------------------------------------------------------
/**
    @class GraphicsFeature::GraphicsFeatureUnit

    Sets up the core rendering system and provides properties and managers for
    default usage, such as rendering models, animations, particles, etc.

    @copyright
    (C) 2018-2020 Individual contributors, see AUTHORS file
*/
#include "game/featureunit.h"
#if WITH_NEBULA_EDITOR
#include "http/httprequest.h"
#include "util/array.h"
#endif
#include "graphics/graphicsserver.h"
#include "graphics/view.h"
#include "input/inputserver.h"
#include "managers/cameramanager.h"
#include "core/cvar.h"

#include "terrain/terraincontext.h"

//------------------------------------------------------------------------------
namespace GraphicsFeature
{

class GraphicsFeatureUnit : public Game::FeatureUnit
{
    __DeclareClass(GraphicsFeatureUnit)
    __DeclareSingleton(GraphicsFeatureUnit)

public:

    /// constructor
    GraphicsFeatureUnit();
    /// destructor
    ~GraphicsFeatureUnit();

    void OnAttach() override;

    /// Called upon activation of feature unit
    void OnActivate() override;
    /// Called upon deactivation of feature unit
    void OnDeactivate() override;
    /// Drop the runtime attaches staged in a world that is cleaned up. Its entity ids come back
    /// around, and a pending add answers for the entity it was staged for
    void OnBeforeCleanup(Game::World* world) override;

    /// called on begin of frame
    void OnBeginFrame() override;
    /// Called before views
    void OnBeforeViews() override;
    /// called in the middle of the feature trigger cycle
    void OnFrame() override;
    /// called at the end of the feature trigger cycle
    void OnEndFrame() override;

#if WITH_NEBULA_EDITOR
    /// queue a deferred automation screenshot request
    void RequestScreenshotResponse(const Ptr<Http::HttpRequest>& request);
#endif

    /// called when game debug visualization is on
    void OnRenderDebug() override;

    /// Set window title
    void SetWindowTitle(const Util::StringAtom& title);

    /// run without a window and without a view to render into: the graphics contexts, the device
    /// and the component registrations all come up, only the window and its main view stay away.
    /// A headless run that needs the project's render components to exist, to read and write scene
    /// files for instance, uses this. Must be done before OnActivate!
    void SetWindowless(bool enabled);

    /// Set Graphics Debugging on/off
    void SetGraphicsDebugging(bool value);

    /// retrieve the default view
    Graphics::ViewId GetDefaultView() const;

    /// retrieve the default view handle
    ViewHandle GetDefaultViewHandle() const;

    /// set framescript. must be done before OnActivate!
    void SetFrameScript(IO::URI const& uri);


    Graphics::GraphicsEntityId globalLight;

private:
#if WITH_NEBULA_EDITOR
    /// finish all deferred automation screenshot requests
    void CompleteScreenshotRequests(bool capture);
    Util::Array<Ptr<Http::HttpRequest>> pendingScreenshotRequests;
#endif

    IO::URI defaultFrameScript;
    Util::StringAtom title;
    Graphics::ViewId defaultView;

    Ptr<Graphics::GraphicsServer> gfxServer;
    Ptr<Input::InputServer> inputServer;
    CoreGraphics::WindowId mainWindow;

    Ptr<Game::Manager> graphicsManager;
    Ptr<Game::Manager> cameraManager;

    // no window, no main view: see SetWindowless
    bool windowless;

    ViewHandle defaultViewHandle;

    Core::CVar* r_debug;
    Core::CVar* r_show_frame_inspector;
};

//------------------------------------------------------------------------------
/**
*/
inline void
GraphicsFeature::GraphicsFeatureUnit::SetGraphicsDebugging(bool value)
{
    Core::CVarWriteInt(this->r_debug, 2);
}

//------------------------------------------------------------------------------
/**
*/
inline void 
GraphicsFeatureUnit::SetWindowTitle(const Util::StringAtom& title)
{
    this->title = title;
    if (this->mainWindow != CoreGraphics::InvalidWindowId)
    {
        CoreGraphics::WindowSetTitle(this->mainWindow, title.AsString());
    }
}

//------------------------------------------------------------------------------
/**
*/
inline void
GraphicsFeatureUnit::SetWindowless(bool enabled)
{
    this->windowless = enabled;
}

//------------------------------------------------------------------------------
/**
*/
inline Graphics::ViewId
GraphicsFeatureUnit::GetDefaultView() const
{
    return this->defaultView;
}

//------------------------------------------------------------------------------
/**
*/
inline ViewHandle
GraphicsFeatureUnit::GetDefaultViewHandle() const
{
    return this->defaultViewHandle;
}

//------------------------------------------------------------------------------
/**
*/
inline void
GraphicsFeatureUnit::SetFrameScript(IO::URI const& uri)
{
    this->defaultFrameScript = uri;
}

} // namespace GraphicsFeature
//------------------------------------------------------------------------------
