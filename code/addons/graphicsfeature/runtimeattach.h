#pragma once
//------------------------------------------------------------------------------
/**
    @file graphicsfeature/runtimeattach.h

    Tracking for the runtime halves that authored components attach to their entity. An authored
    component names what the entity is, a runtime component holds what the running world made for
    it. The authored half asks for the runtime half when it initializes, and takes it back when it
    goes away.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "game/entity.h"
#include "game/componentid.h"

namespace Game
{
    class World;
}

namespace GraphicsFeature
{

/// Give the entity the runtime component, once. Safe to call again while the add is still on its
/// way to the entity's table
void AttachRuntimeComponent(Game::World* world, Game::Entity entity, Game::ComponentId runtime);

/// Take the runtime component back. The entity can already be gone, and a staged add that never
/// landed is marked as not pending so the entity's next initialization can stage it again
void DetachRuntimeComponent(Game::World* world, Game::Entity entity, Game::ComponentId runtime);

/// Drop the pending mark of an add when the runtime component it staged initializes
void ClearRuntimeAttachPending(Game::World* world, Game::Entity entity, Game::ComponentId runtime);

/// Drop the pending marks of everything staged in a world, when the world is cleaned up. Its entity
/// ids are handed out again, and a pending add that outlives them would answer for the new entity
void ClearRuntimeAttachPendingWorld(Game::World* world);

} // namespace GraphicsFeature
