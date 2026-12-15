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
#include "game/world.h"
#include "util/delegate.h"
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

    Graphics::CameraContext::RegisterEntity(data.gid);
    Graphics::CameraContext::AddLODCamera(data.gid);
    Graphics::CameraContext::SetupProjectionFov(data.gid, 1.0f, Math::deg2rad(70.f), 0.01f, 1000.0f);
    Visibility::ObserverContext::RegisterEntity(data.gid);
    Visibility::ObserverContext::Setup(data.gid, Visibility::VisibilityEntityType::Camera, ViewGetStageMask(view));
    ViewSetCamera(view, data.gid);

    return id;
}

//------------------------------------------------------------------------------
/**
*/
void
CameraManager::ResolveCamera(Game::World* world, Game::Entity entity)
{
    if (!world->HasComponent<Camera>(entity))
        return;

    const Camera camera = world->GetComponent<Camera>(entity);
    if (!camera.enabled)
        return;

    for (ViewData& data : Singleton->viewHandleMap)
    {
        if (data.candidate != Game::Entity::Invalid() && camera.priority <= data.candidatePriority)
            continue;
        data.candidate = entity;
        data.candidatePriority = camera.priority;
    }
}

//------------------------------------------------------------------------------
/**
*/
void
CameraManager::OnFrame()
{
    Manager::OnFrame();

    Game::World* world = Game::GetWorld(WORLD_DEFAULT);
    if (world == nullptr)
        return;

    for (ViewData& data : viewHandleMap)
    {
        data.candidate = Game::Entity::Invalid();
        data.candidatePriority = 0;
        if (data.entity != Game::Entity::Invalid() && world->HasComponent<Camera>(data.entity))
        {
            const Camera camera = world->GetComponent<Camera>(data.entity);
            if (camera.enabled)
            {
                data.candidate = data.entity;
                data.candidatePriority = camera.priority;
            }
        }
    }

    world->EnumerateEntities(Util::Delegate<void(Game::World*, Game::Entity)>::FromMethod<CameraManager, &CameraManager::ResolveCamera>(this));

    for (ViewData& data : viewHandleMap)
    {
        if (data.candidate == Game::Entity::Invalid())
            continue;

        const Camera camera = world->GetComponent<Camera>(data.candidate);
        const Game::Position pos = world->GetComponent<Game::Position>(data.candidate);
        const Game::Orientation orient = world->GetComponent<Game::Orientation>(data.candidate);

        // an aspect of 0 on the component is the windows aspect
        float aspect = camera.aspectRatio;
        if (aspect <= 0.0f)
        {
            if (CoreGraphics::MainWindow != CoreGraphics::InvalidWindowId)
            {
                const CoreGraphics::DisplayMode mode = CoreGraphics::WindowGetDisplayMode(CoreGraphics::MainWindow);
                if (mode.GetHeight() > 0)
                    aspect = mode.GetAspectRatio();
            }
            if (aspect <= 0.0f)
                aspect = 1.0f;
        }

        if (camera.projectionMode == ProjectionMode::Orthographic)
            Graphics::CameraContext::SetupOrthographic(data.gid, camera.orthographicWidth, camera.orthographicWidth * aspect, camera.zNear, camera.zFar);
        else
            Graphics::CameraContext::SetupProjectionFov(data.gid, aspect, Math::deg2rad(camera.fieldOfView), camera.zNear, camera.zFar);

        const Math::mat4 worldTransform = Math::trs(pos, orient, Math::vec3(1.0f));
        Graphics::CameraContext::SetView(data.gid, Math::inverse(worldTransform));

        data.entity = data.candidate;
    }
}

//------------------------------------------------------------------------------
/**
*/
void
CameraManager::OnActivate()
{
    Manager::OnActivate();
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

//------------------------------------------------------------------------------
/**
*/
Game::Entity
CameraManager::GetActiveCamera(ViewHandle handle)
{
    n_assert(CameraManager::HasInstance());
    if (!Singleton->viewHandlePool.IsValid(handle))
        return Game::Entity::Invalid();
    return Singleton->viewHandleMap[Ids::Index(handle)].entity;
}

} // namespace GraphicsFeature
