#pragma once
//------------------------------------------------------------------------------
/**
    PhysicsFeature::ScriptApi

    The script facing side of the physics feature.

    This is compiled as an object library. The app links nsharp with -Wl,--exclude-libs,ALL, so a
    NEBULA_EXPORT symbol inside this module's archive does not reach the executable's dynamic
    symbol table, and [DllImport("__Internal")] cannot resolve it.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "core/types.h"
#include "math/vec3.h"
#include "nsharp/nsconfig.h"
#include "components/physicsfeature.h"

namespace PhysicsFeature
{
namespace ScriptApi
{

NEBULA_EXPORT bool Physics_IsActorValid(uint32_t actorId);
NEBULA_EXPORT float Physics_GetMass(uint32_t actorId);
NEBULA_EXPORT void Physics_SetMass(uint32_t actorId, float mass);
NEBULA_EXPORT float Physics_GetAngularDamping(uint32_t actorId);
NEBULA_EXPORT void Physics_SetAngularDamping(uint32_t actorId, float damping);
NEBULA_EXPORT bool Physics_IsSleeping(uint32_t actorId);
NEBULA_EXPORT void Physics_WakeUp(uint32_t actorId);
NEBULA_EXPORT void Physics_Sleep(uint32_t actorId);

NEBULA_EXPORT Math::vec3 Physics_GetVelocity(uint32_t actorId);
NEBULA_EXPORT void Physics_SetVelocity(uint32_t actorId, Math::vec3 velocity);
NEBULA_EXPORT Math::vec3 Physics_GetAngularVelocity(uint32_t actorId);
NEBULA_EXPORT void Physics_SetAngularVelocity(uint32_t actorId, Math::vec3 velocity);

NEBULA_EXPORT Math::vec3 Physics_GetCenterOfMass(uint32_t actorId);
NEBULA_EXPORT float Physics_GetPointImpulseResponse(uint32_t actorId, Math::vec3 point, Math::vec3 direction);
NEBULA_EXPORT void Physics_SetActorTransform(uint32_t actorId, Math::vec3 position, Math::quat orientation);
NEBULA_EXPORT void Physics_SetActorRotation(uint32_t actorId, Math::quat orientation);

NEBULA_EXPORT void Physics_AddForce(uint32_t actorId, Math::vec3 force);
NEBULA_EXPORT void Physics_AddImpulse(uint32_t actorId, Math::vec3 impulse);
NEBULA_EXPORT void Physics_AddImpulseAtPoint(uint32_t actorId, Math::vec3 impulse, Math::vec3 point);
NEBULA_EXPORT void Physics_AddTorque(uint32_t actorId, Math::vec3 torque);

NEBULA_EXPORT uint32_t Physics_GetSceneForWorld(uint32_t worldId);

NEBULA_EXPORT bool Physics_Raycast(uint32_t scene, Math::point origin, Math::vector direction, float maxDistance, PhysicsFeature::RaycastHit* outHit, const PhysicsFeature::QueryFilter* filter);
NEBULA_EXPORT bool Physics_SegmentCast(uint32_t scene, Math::point from, Math::point to, PhysicsFeature::RaycastHit* outHit, const PhysicsFeature::QueryFilter* filter);

NEBULA_EXPORT bool Physics_SphereCast(uint32_t scene, Math::point center, float radius, Math::vector direction, float maxDistance, PhysicsFeature::ShapeCastHit* outHit, const PhysicsFeature::QueryFilter* filter);
NEBULA_EXPORT bool Physics_SphereCastAny(uint32_t scene, Math::point center, float radius, Math::vector direction, float maxDistance, PhysicsFeature::ShapeCastHit* outHit, const PhysicsFeature::QueryFilter* filter);
NEBULA_EXPORT bool Physics_BoxCast(uint32_t scene, Math::point center, Math::quat orientation, Math::vec3 halfExtents, Math::vector direction, float maxDistance, PhysicsFeature::ShapeCastHit* outHit, const PhysicsFeature::QueryFilter* filter);
NEBULA_EXPORT bool Physics_BoxCastAny(uint32_t scene, Math::point center, Math::quat orientation, Math::vec3 halfExtents, Math::vector direction, float maxDistance, PhysicsFeature::ShapeCastHit* outHit, const PhysicsFeature::QueryFilter* filter);

NEBULA_EXPORT uint32_t Physics_OverlapSphere(uint32_t scene, Math::point center, float radius, PhysicsFeature::OverlapHit* outBuffer, uint32_t maxCount, const PhysicsFeature::QueryFilter* filter);
NEBULA_EXPORT uint32_t Physics_OverlapBox(uint32_t scene, Math::point center, Math::quat orientation, Math::vec3 halfExtents, PhysicsFeature::OverlapHit* outBuffer, uint32_t maxCount, const PhysicsFeature::QueryFilter* filter);

NEBULA_EXPORT uint32_t Physics_ReadTriggerEvents(uint32_t scene, PhysicsFeature::TriggerEvent* outBuffer, uint32_t maxCount);


NEBULA_EXPORT bool Physics_IsCharacterValid(uint32_t characterId);

NEBULA_EXPORT Math::vec3 Physics_GetCharacterFootPosition(uint32_t characterId);
NEBULA_EXPORT Math::vec3 Physics_GetCharacterCenterPosition(uint32_t characterId);

/// The collision bits the move answered with, as a bitfield: bit 0 sides, bit 1 up, bit 2 down
NEBULA_EXPORT uint32_t Physics_MoveCharacter(uint32_t characterId, Math::vec3 displacement, float minDist, float timeSinceLastMove);

NEBULA_EXPORT void Physics_SetCharacterPosition(uint32_t characterId, Math::vec3 footPosition);
NEBULA_EXPORT void Physics_SetCharacterHeight(uint32_t characterId, float newHeight);

NEBULA_EXPORT bool Physics_IsJointValid(uint32_t jointId);

/// The angle of a hinge or the angle around the X axis of a D6 or fixed joint, in degrees. 0 for a distance joint or an id which names no joint
NEBULA_EXPORT float Physics_GetJointAngle(uint32_t jointId);

/// Tells the feature that a script wrote a physics component of the entity, which a write from a script does not do by itself
NEBULA_EXPORT void Physics_MarkComponentChanged(uint64_t entity, uint32_t componentId);

} // namespace ScriptApi
} // namespace PhysicsFeature
