#pragma once
//------------------------------------------------------------------------------
/**
    NavigationFeature::ScriptApi

    The script facing side of the navigation feature: moving NavAgents.

    Compiled as an object library the app puts into its executable, like the physics feature's script api, so
    [DllImport("__Internal")] finds the entry points.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "core/types.h"
#include "math/vec3.h"
#include "nsharp/nsconfig.h"

namespace NavigationFeature
{
namespace ScriptApi
{

/// walk to a target, false if the entity has no NavAgent
NEBULA_EXPORT bool Nav_SetMoveTarget(uint64_t entity, Math::vec3 target);
/// stop where the agent is
NEBULA_EXPORT void Nav_StopMoving(uint64_t entity);
/// NavigationFeature::MoveState as an int
NEBULA_EXPORT int Nav_GetMoveState(uint64_t entity);
/// the velocity the crowd moves the agent with
NEBULA_EXPORT Math::vec3 Nav_GetVelocity(uint64_t entity);
/// change how fast the agent walks
NEBULA_EXPORT void Nav_SetMaxSpeed(uint64_t entity, float maxSpeed);
/// put the agent in an agent group, 0 to 8: it doesn't walk through doors closed to its group
NEBULA_EXPORT void Nav_SetAgentGroup(uint64_t entity, int group);
/// cut a box out of the navmesh of an agent kind, turned by yRotation radians around the vertical axis; 0 if it can't
NEBULA_EXPORT uint32_t Nav_AddBoxObstacle(const char* agentKind, Math::vec3 center, Math::vec3 halfExtents, float yRotation);
/// cut a vertical cylinder standing on base out of the navmesh of an agent kind; 0 if it can't
NEBULA_EXPORT uint32_t Nav_AddCylinderObstacle(const char* agentKind, Math::vec3 base, float radius, float height);
/// give the surface under an obstacle back
NEBULA_EXPORT bool Nav_RemoveObstacle(const char* agentKind, uint32_t obstacle);
/// a door over the polygons of a baked area in a box turned by yRotation radians around the vertical axis, closed ones are left out of paths; 0 if it can't
NEBULA_EXPORT uint32_t Nav_AddDoor(const char* agentKind, const char* area, Math::vec3 center, Math::vec3 halfExtents, float yRotation, bool open, uint32_t closedToGroups);
/// open or close a door
NEBULA_EXPORT bool Nav_SetDoorOpen(const char* agentKind, uint32_t door, bool open);
/// remove a door, its polygons are open again
NEBULA_EXPORT bool Nav_RemoveDoor(const char* agentKind, uint32_t door);
/// a path on the navmesh of an agent kind: writes up to maxPoints corners as x, y, z floats and the PathStatus, returns the number of corners
NEBULA_EXPORT int Nav_FindPath(const char* agentKind, Math::vec3 start, Math::vec3 end, float* outPoints, int maxPoints, int* outStatus, int agentGroup);
/// walk along the navmesh from start towards end; true and the point where it stops (x, y, z floats) if an edge is in the way
NEBULA_EXPORT bool Nav_Raycast(const char* agentKind, Math::vec3 start, Math::vec3 end, float* outHit, int agentGroup);

} // namespace ScriptApi
} // namespace NavigationFeature
