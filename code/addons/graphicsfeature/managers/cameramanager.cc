//------------------------------------------------------------------------------
//  cameramanager.cc
//  (C) 2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "application/stdneb.h"
#include "cameramanager.h"
#include "graphics/graphicsentity.h"
#include "graphics/graphicsserver.h"
#include "graphics/cameracontext.h"
#include "visibility/visibilitycontext.h"
#include "game/gameserver.h"
#include "basegamefeature/components/basegamefeature.h"
#include "basegamefeature/components/position.h"
#include "basegamefeature/components/orientation.h"

namespace GraphicsFeature
{

__ImplementClass(GraphicsFeature::CameraManager, 'CaMa', Game::Manager);
__ImplementSingleton(CameraManager)

//------------------------------------------------------------------------------
/**
*/
CameraManager::CameraManager()
{
    __ConstructSingleton
}

//------------------------------------------------------------------------------
/**
*/
CameraManager::~CameraManager()
{
    __DestructSingleton
}

//------------------------------------------------------------------------------
/**
*/
ViewHandle
CameraManager::RegisterView(const Graphics::ViewId view)
{
    n_assert(CameraManager::HasInstance());
    Ids::Id32 id;
    Singleton->viewHandlePool.Allocate(id);
    ViewData data;
    data.gid = Graphics::CreateEntity();
    data.view = view;
    if (Singleton->viewHandleMap.Size() <= Ids::Index(id))
        Singleton->viewHandleMap.Append(data);
    else
        Singleton->viewHandleMap[Ids::Index(id)] = data;
    
    if (ViewGetCamera(view) != Graphics::GraphicsEntityId::Invalid())
        n_warning("WARNING: View already has a camera entity assigned which is being overridden!\n");

    auto displayMode = CoreGraphics::WindowGetDisplayMode(CoreGraphics::MainWindow);

    Graphics::CameraContext::RegisterEntity(data.gid);
    Graphics::CameraContext::AddLODCamera(data.gid);
    Graphics::CameraContext::SetupProjectionFov(data.gid, displayMode.GetAspectRatio(), Math::deg2rad(60.f), 0.01f, 1000.0f);
    Visibility::ObserverContext::RegisterEntity(data.gid);
    Visibility::ObserverContext::Setup(data.gid, Visibility::VisibilityEntityType::Camera, ViewGetStageMask(view));
    ViewSetCamera(view, data.gid);

    return id;
}

//------------------------------------------------------------------------------
/**
*/
void
UpdateCameraSettings(Graphics::GraphicsEntityId gid, Camera& settings, Camera const& change)
{
    // check for changes
    bool changed = false;
    changed |= settings.fieldOfView != change.fieldOfView;
    changed |= settings.orthographicWidth != change.orthographicWidth;
    changed |= settings.projectionMode != change.projectionMode;
    changed |= settings.zFar != change.zFar;
    changed |= settings.zNear != change.zNear;
    changed |= settings.aspectRatio != change.aspectRatio;

    if (changed)
    {
        if (change.projectionMode == ProjectionMode::Perspective)
            Graphics::CameraContext::SetupProjectionFov(gid, change.aspectRatio, Math::deg2rad(change.fieldOfView), change.zNear, change.zFar);
        else
            Graphics::CameraContext::SetupOrthographic(gid, change.orthographicWidth, change.orthographicWidth * change.aspectRatio, change.zNear, change.zFar);
        settings = change;
    }
    else
    {
        settings.localTransform = change.localTransform;
    }
}

//------------------------------------------------------------------------------
/**
*/
void
CameraManager::InitUpdateCameraProcessor()
{
    Game::World* world = Game::GetWorld(WORLD_DEFAULT);
    // Setup processor that handles both worldtransform and camera (heirarchy)
    Game::ProcessorBuilder(world, "CameraManager.UpdateCameraWorldTransform")
        .Func(
            [](Game::World*, Camera const& camera, Game::Position const& parentPosition, Game::Orientation const& parentOrientation)
            {
                if (IsViewHandleValid(camera.viewHandle))
                {
                    Graphics::GraphicsEntityId gid = Singleton->viewHandleMap[Ids::Index(camera.viewHandle)].gid;
                    Camera& settings = Singleton->viewHandleMap[Ids::Index(camera.viewHandle)].currentSettings;
                    UpdateCameraSettings(gid, settings, camera);
                    // The entity places the camera in the world, and localTransform is a view matrix in the
                    // entity's space: the view takes world points into the entity's space first, with the
                    // inverse of the entity's transform, then through localTransform. The right matrix of a
                    // product applies first
                    Math::mat4 entityWorld = Math::translation(parentPosition) * Math::rotationquat(parentOrientation);
                    Graphics::CameraContext::SetView(gid, settings.localTransform * Math::inverse(entityWorld));
                }
            }
        )
        .RunInEditor()
        .Build();
}

//------------------------------------------------------------------------------
/**
*/
void
CameraManager::OnActivate()
{
    Manager::OnActivate();
    this->InitUpdateCameraProcessor();
}

//------------------------------------------------------------------------------
/**
*/
void
CameraManager::OnDeactivate()
{
    Manager::OnDeactivate();
    n_assert(CameraManager::HasInstance());
}

//------------------------------------------------------------------------------
/**
*/
Math::mat4
CameraManager::GetProjection(ViewHandle handle)
{
    n_assert(CameraManager::HasInstance());
    auto gid = Singleton->viewHandleMap[Ids::Index(handle)].gid;
    return Graphics::CameraContext::GetProjection(gid);
}

//------------------------------------------------------------------------------
/**
*/
Math::mat4
CameraManager::GetLocalTransform(ViewHandle handle)
{
    n_assert(CameraManager::HasInstance());
    auto gid = Singleton->viewHandleMap[Ids::Index(handle)].gid;
    return Graphics::CameraContext::GetTransform(gid);
}

} // namespace Game
