//------------------------------------------------------------------------------
//  @file graphicsfeature/runtimeattach.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "application/stdneb.h"
#include "runtimeattach.h"
#include "game/world.h"
#include "memdb/database.h"
#include "memdb/table.h"

namespace GraphicsFeature
{

//------------------------------------------------------------------------------
/**
*/
struct PendingRuntimeAttach
{
    Game::World* world;
    Game::Entity entity;
    Game::ComponentId component;
};

static Util::Array<PendingRuntimeAttach> pendingRuntimeAttach;

//------------------------------------------------------------------------------
/**
*/
static bool
IsRuntimeAttachPending(Game::World* world, Game::Entity entity, Game::ComponentId component)
{
    bool found = false;
    for (IndexT i = pendingRuntimeAttach.Size(); i-- > 0;)
    {
        if (pendingRuntimeAttach[i].world == world && !world->IsValid(pendingRuntimeAttach[i].entity))
            pendingRuntimeAttach.EraseIndexSwap(i);
        else if (pendingRuntimeAttach[i].world == world && pendingRuntimeAttach[i].entity == entity &&
                 pendingRuntimeAttach[i].component == component)
            found = true;
    }
    return found;
}

//------------------------------------------------------------------------------
/**
*/
void
ClearRuntimeAttachPending(Game::World* world, Game::Entity entity, Game::ComponentId component)
{
    for (IndexT i = 0; i < pendingRuntimeAttach.Size(); i++)
    {
        if (pendingRuntimeAttach[i].world == world && pendingRuntimeAttach[i].entity == entity &&
            pendingRuntimeAttach[i].component == component)
        {
            pendingRuntimeAttach.EraseIndexSwap(i);
            return;
        }
    }
}

//------------------------------------------------------------------------------
/**
*/
void
ClearRuntimeAttachPendingWorld(Game::World* world)
{
    for (IndexT i = pendingRuntimeAttach.Size(); i-- > 0;)
    {
        if (pendingRuntimeAttach[i].world == world)
            pendingRuntimeAttach.EraseIndexSwap(i);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
AttachRuntimeComponent(Game::World* world, Game::Entity entity, Game::ComponentId runtime)
{
    if (world == nullptr)
        return;

    if (world->HasComponent(entity, runtime) || IsRuntimeAttachPending(world, entity, runtime))
        return;

    pendingRuntimeAttach.Append({ world, entity, runtime });
    world->AddComponent(entity, runtime);
}

//------------------------------------------------------------------------------
/**
*/
void
DetachRuntimeComponent(Game::World* world, Game::Entity entity, Game::ComponentId runtime)
{
    if (world == nullptr)
        return;

    if (!world->IsValid(entity) || !world->HasInstance(entity))
    {
        ClearRuntimeAttachPending(world, entity, runtime);
        return;
    }

    const MemDb::TableId table = world->GetEntityMapping(entity).table;
    if (!world->GetDatabase()->GetTable(table).HasAttribute(runtime))
        return;

    ClearRuntimeAttachPending(world, entity, runtime);
    world->RemoveComponent(entity, runtime);
}

} // namespace GraphicsFeature
