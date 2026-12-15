#pragma once
//------------------------------------------------------------------------------
/**
    @class  GraphicsFeature::CameraManager

    Picks which camera entity drives which view, and writes its projection and view onto the
    camera entity the view draws with. A view gets the enabled Camera component with the highest
    priority; a tie keeps the camera that is already driving it, so two cameras with the same
    priority do not move the view between frames.

    @copyright
    (C) 2020-2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "core/refcounted.h"
#include "core/singleton.h"
#include "game/manager.h"
#include "game/entity.h"
#include "ids/idgenerationpool.h"
#include "graphics/graphicsentity.h"
#include "math/vec3.h"
#include "graphicsfeature/components/camera.h"
#include "graphics/view.h"

namespace Graphics
{
    class View;
}

namespace GraphicsFeature
{

typedef uint ViewHandle;

class CameraManager : public Game::Manager
{
    __DeclareClass(CameraManager)
    __DeclareSingleton(CameraManager)
public:
    CameraManager();
    virtual ~CameraManager();

    void OnActivate() override;
    void OnDeactivate() override;
    void OnFrame() override;

    /// register a view
    static ViewHandle RegisterView(const Graphics::ViewId view);

    /// check if viewhandle is valid
    static bool IsViewHandleValid(ViewHandle handle);

    /// getter for projection matrix
    static Math::mat4 GetProjection(ViewHandle handle);

    static Math::mat4 GetLocalTransform(ViewHandle handle);

    /// the game entity whose Camera component drives this view, Invalid when the world has no
    /// enabled camera to put on it
    static Game::Entity GetActiveCamera(ViewHandle handle);

private:
    /// one entity's Camera, against the best the manager has for every view
    void ResolveCamera(Game::World* world, Game::Entity entity);

    struct ViewData
    {
        /// the camera entity the view draws with, registered with the camera and observer contexts
        Graphics::GraphicsEntityId gid;
        Graphics::ViewId view;
        /// the entity whose camera drove this view last frame, the starting point of the choice
        Game::Entity entity = Game::Entity::Invalid();
        /// the best camera for this view this frame, seeded with the entity that drove it before
        Game::Entity candidate = Game::Entity::Invalid();
        int candidatePriority = 0;
    };

    Util::Array<ViewData> viewHandleMap;
    Ids::IdGenerationPool viewHandlePool;
};

//------------------------------------------------------------------------------
/**
*/
inline bool
CameraManager::IsViewHandleValid(ViewHandle handle)
{
    n_assert(CameraManager::HasInstance());
    return CameraManager::Singleton->viewHandlePool.IsValid(handle);
}

} // namespace GraphicsFeature
