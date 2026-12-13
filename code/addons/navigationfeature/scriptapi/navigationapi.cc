//------------------------------------------------------------------------------
//  navigationapi.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "navigationapi.h"
#include "game/world.h"
#include "navigationfeature/managers/agentmanager.h"
#include "navigationfeature/managers/navigationmanager.h"
#include "navigationfeature/navquery.h"
#include "game/api.h"

namespace NavigationFeature
{
namespace ScriptApi
{

//------------------------------------------------------------------------------
/**
*/
static Game::World*
WorldOf(uint64_t entity, Game::Entity& outEntity)
{
    outEntity = Game::Entity::FromId(entity);
    Game::World* world = Game::GetWorld(outEntity.world);
    if (world == nullptr || !world->IsValid(outEntity))
    {
        return nullptr;
    }
    return world;
}

//------------------------------------------------------------------------------
/**
*/
bool
Nav_SetMoveTarget(uint64_t entity, Math::vec3 target)
{
    Game::Entity e;
    Game::World* world = WorldOf(entity, e);
    return world != nullptr && SetMoveTarget(world, e, Math::point(target));
}

//------------------------------------------------------------------------------
/**
*/
void
Nav_StopMoving(uint64_t entity)
{
    Game::Entity e;
    Game::World* world = WorldOf(entity, e);
    if (world != nullptr)
    {
        StopMoving(world, e);
    }
}

//------------------------------------------------------------------------------
/**
*/
int
Nav_GetMoveState(uint64_t entity)
{
    Game::Entity e;
    Game::World* world = WorldOf(entity, e);
    return world != nullptr ? (int)GetMoveState(world, e) : (int)MoveState::Idle;
}

//------------------------------------------------------------------------------
/**
*/
Math::vec3
Nav_GetVelocity(uint64_t entity)
{
    Game::Entity e;
    Game::World* world = WorldOf(entity, e);
    return world != nullptr ? GetAgentVelocity(world, e) : Math::vec3(0.0f);
}

//------------------------------------------------------------------------------
/**
*/
void
Nav_SetMaxSpeed(uint64_t entity, float maxSpeed)
{
    Game::Entity e;
    Game::World* world = WorldOf(entity, e);
    if (world != nullptr)
    {
        SetAgentMaxSpeed(world, e, maxSpeed);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
Nav_SetAgentGroup(uint64_t entity, int group)
{
    Game::Entity e;
    Game::World* world = WorldOf(entity, e);
    if (world != nullptr)
    {
        SetAgentGroup(world, e, group);
    }
}

//------------------------------------------------------------------------------
/**
    The navmesh of an agent kind in the default world, invalid if none is loaded
*/
static Navigation::NavMeshId
NavMeshOf(const char* agentKind)
{
    Game::World* world = Game::GetWorld(WORLD_DEFAULT);
    if (world == nullptr || agentKind == nullptr)
    {
        return Navigation::InvalidNavMeshId;
    }
    return FindNavMesh(world, agentKind);
}

//------------------------------------------------------------------------------
/**
*/
uint32_t
Nav_AddBoxObstacle(const char* agentKind, Math::vec3 center, Math::vec3 halfExtents, float yRotation)
{
    Navigation::NavMeshId navMesh = NavMeshOf(agentKind);
    if (navMesh == Navigation::InvalidNavMeshId)
    {
        return 0;
    }
    return AddBoxObstacle(navMesh, Math::point(center), halfExtents, yRotation);
}

//------------------------------------------------------------------------------
/**
*/
uint32_t
Nav_AddCylinderObstacle(const char* agentKind, Math::vec3 base, float radius, float height)
{
    Navigation::NavMeshId navMesh = NavMeshOf(agentKind);
    if (navMesh == Navigation::InvalidNavMeshId)
    {
        return 0;
    }
    return AddCylinderObstacle(navMesh, Math::point(base), radius, height);
}

//------------------------------------------------------------------------------
/**
*/
bool
Nav_RemoveObstacle(const char* agentKind, uint32_t obstacle)
{
    Navigation::NavMeshId navMesh = NavMeshOf(agentKind);
    if (navMesh == Navigation::InvalidNavMeshId || obstacle == 0)
    {
        return false;
    }
    return RemoveObstacle(navMesh, obstacle);
}

//------------------------------------------------------------------------------
/**
*/
uint32_t
Nav_AddDoor(const char* agentKind, const char* area, Math::vec3 center, Math::vec3 halfExtents, float yRotation, bool open, uint32_t closedToGroups)
{
    Navigation::NavMeshId navMesh = NavMeshOf(agentKind);
    if (navMesh == Navigation::InvalidNavMeshId || area == nullptr)
    {
        return 0;
    }
    return AddDoor(navMesh, area, Math::point(center), halfExtents, yRotation, open, closedToGroups);
}

//------------------------------------------------------------------------------
/**
*/
bool
Nav_SetDoorOpen(const char* agentKind, uint32_t door, bool open)
{
    Navigation::NavMeshId navMesh = NavMeshOf(agentKind);
    return navMesh != Navigation::InvalidNavMeshId && door != 0 && SetDoorOpen(navMesh, door, open);
}

//------------------------------------------------------------------------------
/**
*/
bool
Nav_RemoveDoor(const char* agentKind, uint32_t door)
{
    Navigation::NavMeshId navMesh = NavMeshOf(agentKind);
    return navMesh != Navigation::InvalidNavMeshId && door != 0 && RemoveDoor(navMesh, door);
}

//------------------------------------------------------------------------------
/**
*/
int
Nav_FindPath(const char* agentKind, Math::vec3 start, Math::vec3 end, float* outPoints, int maxPoints, int* outStatus, int agentGroup)
{
    Navigation::NavMeshId navMesh = NavMeshOf(agentKind);
    if (navMesh == Navigation::InvalidNavMeshId)
    {
        if (outStatus != nullptr)
            *outStatus = (int)PathStatus::Failed;
        return 0;
    }
    const QueryFilter filter = DefaultQueryFilter(agentGroup);
    NavPath path = FindPath(navMesh, Math::point(start), Math::point(end), &filter);
    if (outStatus != nullptr)
        *outStatus = (int)path.status;
    const int count = Math::min((int)path.points.Size(), maxPoints);
    for (int i = 0; i < count && outPoints != nullptr; i++)
    {
        outPoints[i * 3 + 0] = path.points[i].x;
        outPoints[i * 3 + 1] = path.points[i].y;
        outPoints[i * 3 + 2] = path.points[i].z;
    }
    return (int)path.points.Size();
}

//------------------------------------------------------------------------------
/**
*/
bool
Nav_Raycast(const char* agentKind, Math::vec3 start, Math::vec3 end, float* outHit, int agentGroup)
{
    Navigation::NavMeshId navMesh = NavMeshOf(agentKind);
    if (navMesh == Navigation::InvalidNavMeshId)
    {
        return false;
    }
    Math::point hit;
    const QueryFilter filter = DefaultQueryFilter(agentGroup);
    bool blocked = Raycast(navMesh, Math::point(start), Math::point(end), hit, &filter);
    if (outHit != nullptr)
    {
        outHit[0] = hit.x;
        outHit[1] = hit.y;
        outHit[2] = hit.z;
    }
    return blocked;
}

} // namespace ScriptApi
} // namespace NavigationFeature
