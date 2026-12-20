//------------------------------------------------------------------------------
//  @file physicsapi.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "PxConfig.h"
#include "extensions/PxRigidBodyExt.h"
#include "physicsapi.h"
#include "physicsfeature/physicsfeatureunit.h"
#include "physicsfeature/managers/physicsmanager.h"
#include "physics/actorcontext.h"
#include "physics/charactercontext.h"
#include "physics/jointcontext.h"
#include "physics/scenequery.h"
#include "physics/utils.h"
#include "game/world.h"

using namespace physx;

namespace PhysicsFeature
{
namespace ScriptApi
{

// The managed mirror and the physics module both describe a query hit. The layout is the contract
// between them, so this is checked at compile time rather than left to a test
static_assert(sizeof(PhysicsFeature::RaycastHit) == sizeof(Physics::RaycastHit), "RaycastHit layout mismatch between the physics module and the managed mirror");
static_assert(sizeof(PhysicsFeature::ShapeCastHit) == sizeof(Physics::ShapeCastHit), "ShapeCastHit layout mismatch between the physics module and the managed mirror");
static_assert(sizeof(PhysicsFeature::QueryFilter) == sizeof(Physics::QueryFilter), "QueryFilter layout mismatch between the physics module and the managed mirror");
static_assert(sizeof(PhysicsFeature::OverlapHit) == sizeof(Physics::OverlapHit), "OverlapHit layout mismatch between the physics module and the managed mirror");
static_assert(sizeof(PhysicsFeature::TriggerEvent) == sizeof(Physics::TriggerEvent), "TriggerEvent layout mismatch between the physics module and the managed mirror");

static const uint32_t MaxOverlapHits = 256;

//------------------------------------------------------------------------------
/**
    An actor id a script hands in is not one this side resolved, so it has to be checked against the pool
    before it is used. A script can hold an id across a rebuild, and the entity the id named can be gone by
    the time the call comes back
*/
static Physics::ActorId
ResolveActor(uint32_t actorId)
{
    Physics::ActorId const handle(actorId);
    if (!Physics::ActorContext::IsValid(handle))
        return Physics::ActorId(Ids::InvalidId32);

    return handle;
}

//------------------------------------------------------------------------------
/**
    The dynamic body of an actor. Velocity and the sleep state only exist on a dynamic body, so a static or
    kinematic one answers with null and the call does nothing
*/
static PxRigidDynamic*
ResolveDynamic(Physics::ActorId id)
{
    if (id.id == Ids::InvalidId32)
        return nullptr;

    PxRigidActor* actor = Physics::ActorContext::GetPxActor(id);
    PxRigidDynamic* body = actor != nullptr ? actor->is<PxRigidDynamic>() : nullptr;
    if (body != nullptr && body->getRigidBodyFlags().isSet(PxRigidBodyFlag::eKINEMATIC))
        return nullptr;
    return body;
}

//------------------------------------------------------------------------------
/**
*/
bool
Physics_IsActorValid(uint32_t actorId)
{
    return Physics::ActorContext::IsValid(ResolveActor(actorId));
}

//------------------------------------------------------------------------------
/**
    The mass the body actually has. The Rigidbody component's mass is 0 when it is derived from the shape
    volumes and the material densities, so reading the component is not the same as reading the body
*/
float
Physics_GetMass(uint32_t actorId)
{
    Physics::ActorId const id = ResolveActor(actorId);
    if (id.id == Ids::InvalidId32)
        return 0.0f;

    PxRigidBody* body = Physics::ActorContext::GetPxActor(id)->is<PxRigidBody>();
    return body != nullptr ? body->getMass() : 0.0f;
}

//------------------------------------------------------------------------------
/**
*/
float
Physics_GetAngularDamping(uint32_t actorId)
{
    Physics::ActorId const id = ResolveActor(actorId);
    if (id.id == Ids::InvalidId32)
        return 0.0f;

    PxRigidBody* body = Physics::ActorContext::GetPxActor(id)->is<PxRigidBody>();
    return body != nullptr ? body->getAngularDamping() : 0.0f;
}

void
Physics_SetAngularDamping(uint32_t actorId, float damping)
{
    Physics::ActorId const id = ResolveActor(actorId);
    if (id.id == Ids::InvalidId32)
        return;

    PxRigidBody* body = Physics::ActorContext::GetPxActor(id)->is<PxRigidBody>();
    if (body != nullptr)
        body->setAngularDamping(damping);
}

//------------------------------------------------------------------------------
/**
*/
void
Physics_SetMass(uint32_t actorId, float mass)
{
    Physics::ActorId const id = ResolveActor(actorId);
    if (id.id == Ids::InvalidId32)
        return;

    PxRigidBody* body = Physics::ActorContext::GetPxActor(id)->is<PxRigidBody>();
    if (body == nullptr)
        return;

    PxRigidBodyExt::setMassAndUpdateInertia(*body, mass);
}

//------------------------------------------------------------------------------
/**
*/
bool
Physics_IsSleeping(uint32_t actorId)
{
    PxRigidDynamic* body = ResolveDynamic(ResolveActor(actorId));
    return body == nullptr || body->isSleeping();
}

//------------------------------------------------------------------------------
/**
*/
void
Physics_WakeUp(uint32_t actorId)
{
    PxRigidDynamic* body = ResolveDynamic(ResolveActor(actorId));
    if (body != nullptr)
        body->wakeUp();
}

//------------------------------------------------------------------------------
/**
*/
void
Physics_Sleep(uint32_t actorId)
{
    PxRigidDynamic* body = ResolveDynamic(ResolveActor(actorId));
    if (body != nullptr)
        body->putToSleep();
}

//------------------------------------------------------------------------------
/**
*/
Math::vec3
Physics_GetVelocity(uint32_t actorId)
{
    PxRigidDynamic* body = ResolveDynamic(ResolveActor(actorId));
    if (body == nullptr)
        return Math::vec3(0, 0, 0);

    return Px2NebVec(body->getLinearVelocity());
}

//------------------------------------------------------------------------------
/**
*/
void
Physics_SetVelocity(uint32_t actorId, Math::vec3 velocity)
{
    PxRigidDynamic* body = ResolveDynamic(ResolveActor(actorId));
    if (body != nullptr)
        body->setLinearVelocity(Neb2PxVec(velocity));
}

//------------------------------------------------------------------------------
/**
*/
Math::vec3
Physics_GetAngularVelocity(uint32_t actorId)
{
    PxRigidDynamic* body = ResolveDynamic(ResolveActor(actorId));
    if (body == nullptr)
        return Math::vec3(0, 0, 0);

    return Px2NebVec(body->getAngularVelocity());
}

//------------------------------------------------------------------------------
/**
*/
void
Physics_SetAngularVelocity(uint32_t actorId, Math::vec3 angularVelocity)
{
    PxRigidDynamic* body = ResolveDynamic(ResolveActor(actorId));
    if (body != nullptr)
        body->setAngularVelocity(Neb2PxVec(angularVelocity));
}

//------------------------------------------------------------------------------
/**
*/
Math::vec3
Physics_GetCenterOfMass(uint32_t actorId)
{
    Physics::ActorId const id = ResolveActor(actorId);
    if (id.id == Ids::InvalidId32)
        return Math::vec3(0, 0, 0);

    PxRigidActor* pxActor = Physics::ActorContext::GetPxActor(id);
    if (pxActor == nullptr)
        return Math::vec3(0, 0, 0);

    PxRigidBody* body = pxActor->is<PxRigidBody>();
    if (body == nullptr)
        return Px2NebVec(pxActor->getGlobalPose().p);

    return Px2NebVec(body->getGlobalPose().transform(body->getCMassLocalPose()).p);
}

//------------------------------------------------------------------------------
/**
*/
float
Physics_GetPointImpulseResponse(uint32_t actorId, Math::vec3 point, Math::vec3 direction)
{
    Physics::ActorId const id = ResolveActor(actorId);
    if (id.id == Ids::InvalidId32)
        return 0.0f;

    PxRigidBody* body = Physics::ActorContext::GetPxActor(id)->is<PxRigidBody>();
    if (body == nullptr)
        return 0.0f;

    PxTransform const pose = body->getGlobalPose();
    PxTransform const massLocal = body->getCMassLocalPose();
    PxVec3 const lever = Neb2PxVec(point) - pose.transform(massLocal.p);
    PxVec3 const twist = lever.cross(Neb2PxVec(direction));

    // The inverse inertia tensor is stored along its own axes; carry the twist into that frame,
    // scale it and carry it back, the way the simulation answers a torque. The pose quaternions
    // are unit ones, so the conjugate is the inverse
    PxQuat const massSpace = pose.q * massLocal.q;
    PxVec3 const invDiag = body->getMassSpaceInvInertiaTensor();
    PxVec3 local = massSpace.getConjugate().rotate(twist);
    local = PxVec3(local.x * invDiag.x, local.y * invDiag.y, local.z * invDiag.z);
    PxVec3 const twistResponse = massSpace.rotate(local);

    return body->getInvMass() + twist.dot(twistResponse);
}

//------------------------------------------------------------------------------
/**
*/
void
Physics_SetActorTransform(uint32_t actorId, Math::vec3 position, Math::quat orientation)
{
    Physics::ActorId const id = ResolveActor(actorId);
    if (id.id == Ids::InvalidId32)
        return;

    PxRigidActor* actor = Physics::ActorContext::GetPxActor(id);
    if (actor != nullptr)
        actor->setGlobalPose(PxTransform(Neb2PxVec(position), Neb2PxQuat(orientation)));
}

//------------------------------------------------------------------------------
/**
*/
void
Physics_SetActorRotation(uint32_t actorId, Math::quat orientation)
{
    Physics::ActorId const id = ResolveActor(actorId);
    if (id.id == Ids::InvalidId32)
        return;

    PxRigidActor* actor = Physics::ActorContext::GetPxActor(id);
    if (actor == nullptr)
        return;

    PxTransform pose = actor->getGlobalPose();
    pose.q = Neb2PxQuat(orientation);
    actor->setGlobalPose(pose);
}

//------------------------------------------------------------------------------
/**
*/
void
Physics_AddForce(uint32_t actorId, Math::vec3 force)
{
    PxRigidBody* body = ResolveDynamic(ResolveActor(actorId));
    if (body != nullptr)
        body->addForce(Neb2PxVec(force), PxForceMode::eFORCE);
}

//------------------------------------------------------------------------------
/**
*/
void
Physics_AddImpulse(uint32_t actorId, Math::vec3 impulse)
{
    PxRigidBody* body = ResolveDynamic(ResolveActor(actorId));
    if (body != nullptr)
        body->addForce(Neb2PxVec(impulse), PxForceMode::eIMPULSE);
}

//------------------------------------------------------------------------------
/**
*/
void
Physics_AddImpulseAtPoint(uint32_t actorId, Math::vec3 impulse, Math::vec3 point)
{
    PxRigidBody* body = ResolveDynamic(ResolveActor(actorId));
    if (body != nullptr)
        PxRigidBodyExt::addForceAtPos(*body, Neb2PxVec(impulse), Neb2PxVec(point), PxForceMode::eIMPULSE);
}

//------------------------------------------------------------------------------
/**
*/
void
Physics_AddTorque(uint32_t actorId, Math::vec3 torque)
{
    PxRigidBody* body = ResolveDynamic(ResolveActor(actorId));
    if (body != nullptr)
        body->addTorque(Neb2PxVec(torque), PxForceMode::eFORCE);
}

//------------------------------------------------------------------------------
/**
*/
uint32_t
Physics_GetSceneForWorld(uint32_t worldId)
{
    if (!PhysicsFeatureUnit::HasInstance())
        return 0xFFFFFFFF;

    Game::World* world = Game::GetWorld(worldId);
    if (world == nullptr)
        return 0xFFFFFFFF;

    return (uint32_t)PhysicsFeatureUnit::Instance()->SceneForWorld(world);
}

//------------------------------------------------------------------------------
/**
    A query has to see the colliders that are queued but not built yet. Scripts mostly query from OnFrame,
    which runs before the physics frame that drains the queue, so without this a level that was just loaded
    has no ground for the whole first frame, and a body created this frame cannot be hit
*/
static void
FlushPendingBuilds()
{
    PhysicsFeature::PhysicsManager::FlushQueued();
}

//------------------------------------------------------------------------------
/**
    Write a hit into the buffer the managed side owns.

    The fields are assigned one at a time rather than by copying the struct, because the two sides only share
    the field order, not the types. The managed mirror has Vector3 where this side has the 16 byte aligned
    math types, and a managed buffer has no alignment guarantee.
*/
static void
CopyHit(const Physics::RaycastHit& hit, PhysicsFeature::RaycastHit* outHit)
{
    outHit->entity = hit.entity;
    outHit->shapeId = hit.shapeId;
    outHit->distance = hit.distance;
    outHit->faceIndex = hit.faceIndex;

    outHit->point.x = hit.point.x;
    outHit->point.y = hit.point.y;
    outHit->point.z = hit.point.z;

    outHit->normal.x = hit.normal.x;
    outHit->normal.y = hit.normal.y;
    outHit->normal.z = hit.normal.z;
}

//------------------------------------------------------------------------------
/**
    Write a shape cast hit into the buffer the managed side owns.
*/
static void
CopyShapeCastHit(const Physics::ShapeCastHit& hit, PhysicsFeature::ShapeCastHit* outHit)
{
    outHit->entity = hit.entity;
    outHit->shapeId = hit.shapeId;
    outHit->distance = hit.distance;
    outHit->faceIndex = hit.faceIndex;

    outHit->point.x = hit.point.x;
    outHit->point.y = hit.point.y;
    outHit->point.z = hit.point.z;

    outHit->normal.x = hit.normal.x;
    outHit->normal.y = hit.normal.y;
    outHit->normal.z = hit.normal.z;
}

//------------------------------------------------------------------------------
/**
*/
static void
CopyOverlapHit(const Physics::OverlapHit& hit, PhysicsFeature::OverlapHit* outHit)
{
    outHit->entity = hit.entity;
    outHit->shapeId = hit.shapeId;
}

//------------------------------------------------------------------------------
/**
*/
static void
CopyTriggerEvent(const Physics::TriggerEvent& event, PhysicsFeature::TriggerEvent* outEvent)
{
    outEvent->entity = event.entity;
    outEvent->otherEntity = event.otherEntity;
    outEvent->shapeId = event.shapeId;
    outEvent->otherShapeId = event.otherShapeId;
    outEvent->status = (PhysicsFeature::TriggerStatus)event.status;
}

//------------------------------------------------------------------------------
/**
    The filter arrives as a pointer because a blittable managed struct passed with ref is a pointer on this
    side. The excluded actor is named by an id the managed side holds, so it has to be resolved against the
    pool before the query uses it
*/
static Physics::QueryFilter
ResolveFilter(const PhysicsFeature::QueryFilter* filter)
{
    Physics::QueryFilter resolved;
    resolved.group = filter->group;
    resolved.mask = filter->mask;
    resolved.excludeActorId = ResolveActor(filter->excludeActorId);
    return resolved;
}

//------------------------------------------------------------------------------
/**
*/
bool
Physics_Raycast(uint32_t scene, Math::point origin, Math::vector direction, float maxDistance, PhysicsFeature::RaycastHit* outHit, const PhysicsFeature::QueryFilter* filter)
{
    if (outHit == nullptr || filter == nullptr || scene == 0xFFFFFFFF)
        return false;

    FlushPendingBuilds();

    Physics::RaycastHit hit;
    if (!Physics::Raycast((IndexT)scene, origin, direction, maxDistance, hit, ResolveFilter(filter)))
        return false;

    CopyHit(hit, outHit);
    return true;
}

//------------------------------------------------------------------------------
/**
*/
bool
Physics_SegmentCast(uint32_t scene, Math::point from, Math::point to, PhysicsFeature::RaycastHit* outHit, const PhysicsFeature::QueryFilter* filter)
{
    if (outHit == nullptr || filter == nullptr || scene == 0xFFFFFFFF)
        return false;

    FlushPendingBuilds();

    Physics::RaycastHit hit;
    if (!Physics::SegmentCast((IndexT)scene, from, to, hit, ResolveFilter(filter)))
        return false;

    CopyHit(hit, outHit);
    return true;
}

//------------------------------------------------------------------------------
/**
*/
bool
Physics_SphereCast(uint32_t scene, Math::point center, float radius, Math::vector direction, float maxDistance, PhysicsFeature::ShapeCastHit* outHit, const PhysicsFeature::QueryFilter* filter)
{
    if (outHit == nullptr || filter == nullptr || scene == 0xFFFFFFFF)
        return false;

    FlushPendingBuilds();

    Physics::ShapeCastHit hit;
    if (!Physics::SphereCast((IndexT)scene, center, radius, direction, maxDistance, hit, ResolveFilter(filter)))
        return false;

    CopyShapeCastHit(hit, outHit);
    return true;
}

//------------------------------------------------------------------------------
/**
    The first hit found along a swept sphere, which is not necessarily the closest
*/
bool
Physics_SphereCastAny(uint32_t scene, Math::point center, float radius, Math::vector direction, float maxDistance, PhysicsFeature::ShapeCastHit* outHit, const PhysicsFeature::QueryFilter* filter)
{
    if (outHit == nullptr || filter == nullptr || scene == 0xFFFFFFFF)
        return false;

    FlushPendingBuilds();

    Physics::ShapeCastHit hit;
    if (!Physics::SphereCastAny((IndexT)scene, center, radius, direction, maxDistance, hit, ResolveFilter(filter)))
        return false;

    CopyShapeCastHit(hit, outHit);
    return true;
}

//------------------------------------------------------------------------------
/**
*/
bool
Physics_BoxCast(uint32_t scene, Math::point center, Math::quat orientation, Math::vec3 halfExtents, Math::vector direction, float maxDistance, PhysicsFeature::ShapeCastHit* outHit, const PhysicsFeature::QueryFilter* filter)
{
    if (outHit == nullptr || filter == nullptr || scene == 0xFFFFFFFF)
        return false;

    FlushPendingBuilds();

    Math::transform const pose(Math::vec3(center.x, center.y, center.z), orientation);

    Physics::ShapeCastHit hit;
    if (!Physics::BoxCast((IndexT)scene, pose, halfExtents, direction, maxDistance, hit, ResolveFilter(filter)))
        return false;

    CopyShapeCastHit(hit, outHit);
    return true;
}

//------------------------------------------------------------------------------
/**
    The first hit found along a swept box, which is not necessarily the closest
*/
bool
Physics_BoxCastAny(uint32_t scene, Math::point center, Math::quat orientation, Math::vec3 halfExtents, Math::vector direction, float maxDistance, PhysicsFeature::ShapeCastHit* outHit, const PhysicsFeature::QueryFilter* filter)
{
    if (outHit == nullptr || filter == nullptr || scene == 0xFFFFFFFF)
        return false;

    FlushPendingBuilds();

    Math::transform const pose(Math::vec3(center.x, center.y, center.z), orientation);

    Physics::ShapeCastHit hit;
    if (!Physics::BoxCastAny((IndexT)scene, pose, halfExtents, direction, maxDistance, hit, ResolveFilter(filter)))
        return false;

    CopyShapeCastHit(hit, outHit);
    return true;
}

//------------------------------------------------------------------------------
/**
*/
uint32_t
Physics_OverlapSphere(uint32_t scene, Math::point center, float radius, PhysicsFeature::OverlapHit* outBuffer, uint32_t maxCount, const PhysicsFeature::QueryFilter* filter)
{
    if (outBuffer == nullptr || filter == nullptr || scene == 0xFFFFFFFF || maxCount == 0)
        return 0;

    FlushPendingBuilds();

    Physics::OverlapHit hits[MaxOverlapHits];
    uint32_t const count = Physics::OverlapSphere((IndexT)scene, center, radius, hits, maxCount < MaxOverlapHits ? maxCount : MaxOverlapHits, ResolveFilter(filter));

    for (uint32_t i = 0; i < count; i++)
        CopyOverlapHit(hits[i], &outBuffer[i]);

    return count;
}

//------------------------------------------------------------------------------
/**
*/
uint32_t
Physics_OverlapBox(uint32_t scene, Math::point center, Math::quat orientation, Math::vec3 halfExtents, PhysicsFeature::OverlapHit* outBuffer, uint32_t maxCount, const PhysicsFeature::QueryFilter* filter)
{
    if (outBuffer == nullptr || filter == nullptr || scene == 0xFFFFFFFF || maxCount == 0)
        return 0;

    FlushPendingBuilds();

    Math::transform const pose(Math::vec3(center.x, center.y, center.z), orientation);

    Physics::OverlapHit hits[MaxOverlapHits];
    uint32_t const count = Physics::OverlapBox((IndexT)scene, pose, halfExtents, hits, maxCount < MaxOverlapHits ? maxCount : MaxOverlapHits, ResolveFilter(filter));

    for (uint32_t i = 0; i < count; i++)
        CopyOverlapHit(hits[i], &outBuffer[i]);

    return count;
}

//------------------------------------------------------------------------------
/**
*/
uint32_t
Physics_ReadTriggerEvents(uint32_t scene, PhysicsFeature::TriggerEvent* outBuffer, uint32_t maxCount)
{
    if (outBuffer == nullptr || scene == 0xFFFFFFFF || maxCount == 0)
        return 0;

    Physics::Scene& s = Physics::GetScene((IndexT)scene);

    uint32_t written = 0;
    for (const Physics::TriggerEvent& event : s.triggerEventBuffer)
    {
        if (written >= maxCount)
            break;

        CopyTriggerEvent(event, &outBuffer[written]);
        written++;
    }
    return written;
}

//------------------------------------------------------------------------------
/**
*/
static Physics::CharacterId
ResolveCharacter(uint32_t characterId)
{
    Physics::CharacterId const handle(characterId);
    if (!Physics::CharacterContext::IsValid(handle))
        return Physics::CharacterId(Ids::InvalidId32);

    return handle;
}

//------------------------------------------------------------------------------
/**
*/
bool
Physics_IsCharacterValid(uint32_t characterId)
{
    return ResolveCharacter(characterId).id != Ids::InvalidId32;
}

//------------------------------------------------------------------------------
/**
*/
Math::vec3
Physics_GetCharacterFootPosition(uint32_t characterId)
{
    Physics::CharacterId const id = ResolveCharacter(characterId);
    if (id.id == Ids::InvalidId32)
        return Math::vec3(0.0f);

    return Physics::CharacterContext::GetCharacterFootPosition(id);
}

//------------------------------------------------------------------------------
/**
*/
Math::vec3
Physics_GetCharacterCenterPosition(uint32_t characterId)
{
    Physics::CharacterId const id = ResolveCharacter(characterId);
    if (id.id == Ids::InvalidId32)
        return Math::vec3(0.0f);

    return Physics::CharacterContext::GetCharacterCenterPosition(id);
}

//------------------------------------------------------------------------------
/**
    The collision bits as a plain number, because the managed side has no mirror of the engine's bitfield.
    A character which is not in the pool answers with zero, which is no collision.
*/
uint32_t
Physics_MoveCharacter(uint32_t characterId, Math::vec3 displacement, float minDist, float timeSinceLastMove)
{
    Physics::CharacterId const id = ResolveCharacter(characterId);
    if (id.id == Ids::InvalidId32)
        return 0;

    Physics::CharacterCollision collision = Physics::CharacterContext::MoveCharacter(id, displacement, minDist, timeSinceLastMove);

    uint32_t bits = 0;
    if (collision.IsSet(Physics::CharacterCollisionBits::Sides))
        bits |= 1 << 0;
    if (collision.IsSet(Physics::CharacterCollisionBits::Up))
        bits |= 1 << 1;
    if (collision.IsSet(Physics::CharacterCollisionBits::Down))
        bits |= 1 << 2;

    return bits;
}

//------------------------------------------------------------------------------
/**
    A teleport, which is what PhysX documents this as: it does not check for collisions. The position is
    the foot, which is the same thing the entity's Position component holds
*/
void
Physics_SetCharacterPosition(uint32_t characterId, Math::vec3 footPosition)
{
    Physics::CharacterId const id = ResolveCharacter(characterId);
    if (id.id == Ids::InvalidId32)
        return;

    Physics::CharacterContext::SetCharacterPosition(id, footPosition);
}

//------------------------------------------------------------------------------
/**
*/
void
Physics_SetCharacterHeight(uint32_t characterId, float newHeight)
{
    Physics::CharacterId const id = ResolveCharacter(characterId);
    if (id.id == Ids::InvalidId32)
        return;

    Physics::CharacterContext::SetCharacterHeight(id, newHeight);
}

//------------------------------------------------------------------------------
/**
    A joint id a script hands in can name a joint which broke or was rebuilt since the script read it, so it
    is checked against the pool like an actor id.
*/
bool
Physics_IsJointValid(uint32_t jointId)
{
    return Physics::JointContext::IsValid(Physics::ConstraintId(jointId));
}

//------------------------------------------------------------------------------
/**
*/
float
Physics_GetJointAngle(uint32_t jointId)
{
    Physics::ConstraintId const id(jointId);
    if (!Physics::JointContext::IsValid(id))
    {
        return 0.0f;
    }

    if (Physics::JointContext::GetJoint(id).desc.type == Physics::JointType_Distance)
    {
        return 0.0f;
    }

    return Math::rad2deg(Physics::JointContext::GetTwistAngle(id));
}

//------------------------------------------------------------------------------
/**
    The entity names its world, so a script working in any world reaches the right one. An entity which is
    gone is ignored, like the other calls ignore an id which names nothing.
*/
void
Physics_MarkComponentChanged(uint64_t entity, uint32_t componentId)
{
    Game::Entity const e = Game::Entity::FromId(entity);
    Game::World* world = Game::GetWorld(e.world);
    if (world == nullptr || !world->IsValid(e))
    {
        return;
    }

    PhysicsFeature::PhysicsManager::MarkComponentChange(world, e, Game::ComponentId(componentId));
}

} // namespace ScriptApi
} // namespace PhysicsFeature
