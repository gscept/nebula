//------------------------------------------------------------------------------
//  physicsmanager.cc
//  (C) 2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "application/stdneb.h"
#include "physicsmanager.h"
#include "game/gameserver.h"
#include "physics/charactercontext.h"
#include "physicsinterface.h"
#include "physics/actorcontext.h"
#include "resources/resourceserver.h"
#include "components/physicsfeature.h"
#include "basegamefeature/components/basegamefeature.h"
#include "basegamefeature/components/position.h"
#include "basegamefeature/components/orientation.h"
#include "basegamefeature/components/scale.h"
#include "basegamefeature/components/velocity.h"
#include "basegamefeature/managers/transformhierarchy.h"
#include "physicsfeature/physicsfeatureunit.h"

namespace PhysicsFeature
{

__ImplementClass(PhysicsFeature::PhysicsManager, 'PhMa', Game::Manager);
__ImplementSingleton(PhysicsManager)

//------------------------------------------------------------------------------
/**
*/
PhysicsManager::PhysicsManager()
{
    __ConstructSingleton
}

//------------------------------------------------------------------------------
/**
*/
PhysicsManager::~PhysicsManager()
{
    __DestructSingleton
}

//------------------------------------------------------------------------------
/**
    Resolves which entity owns the physx actor a collider belongs to. A collider on a body entity
    resolves to itself, a collider on a child entity resolves to the body of its parent.
*/
static Game::Entity
ResolveBodyEntity(Game::World* world, Game::Entity entity)
{
    for (int i = 0; i < 16 && entity != Game::Entity::Invalid(); i++)
    {
        // an entity which is being deallocated is walked through by its component decay callbacks, and the
        // parent it names can already be gone with it
        if (!world->IsValid(entity))
            break;

        if (world->HasComponent<PhysicsFeature::Rigidbody>(entity) || world->HasComponent<PhysicsFeature::StaticBody>(entity))
            return entity;

        if (!world->HasComponent<Game::HTransform>(entity))
            break;

        Game::Entity const parent = world->GetComponent<Game::HTransform>(entity).parent;
        if (parent == entity)
            break;
        entity = parent;
    }

    return Game::Entity::Invalid();
}

//------------------------------------------------------------------------------
/**
    Checks if the actorid is valid, and if the actor points to the correct entity,
    and returns a valid or invalid actor id based on the check.
*/
static Physics::ActorId
GetValidateActorId(Game::Entity entity, PhysicsFeature::PhysicsActor const& actor)
{
    Physics::ActorId const handle(actor.actorId);
    if (handle.id == Ids::InvalidId32 || !Physics::ActorContext::IsValid(handle))
        return Physics::ActorId(Ids::InvalidId32);
    
    if (Physics::ActorContext::GetActor(handle).userData != (uint64_t)Ids::Id64(entity))
        return Physics::ActorId(Ids::InvalidId32);
        
    return handle;
}

//------------------------------------------------------------------------------
/**
    get the physx actor of the entity
*/
static Physics::ActorId
ResolveActorHandle(Game::World* world, Game::Entity entity)
{
    if (!world->HasComponent<PhysicsFeature::PhysicsActor>(entity))
        return Physics::ActorId(Ids::InvalidId32);

    PhysicsFeature::PhysicsActor actorId = world->GetComponent<PhysicsFeature::PhysicsActor>(entity);
    return GetValidateActorId(entity, actorId);
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::Mark(Game::World* world, Game::Entity entity, uint32_t pending)
{
    if (entity == Game::Entity::Invalid() || !world->IsValid(entity))
    {
        return;
    }

    n_assert(PhysicsManager::HasInstance());

    // The handle is written where FindComponentData finds it: the entity's table, or the chain of staged
    // commands before the add queue has run. The queue copies a staged handle into the table, so the mark is
    // still on it there. A staged handle which is dropped rather than copied is not reachable here, because
    // freeing the id of a deleted entity cuts its chain and leaves the entity invalid, and the queue cuts the
    // chain of a batch before it copies it
    PhysicsFeature::PhysicsActor* self = (PhysicsFeature::PhysicsActor*)
        world->FindComponentData(entity, Game::GetComponentId<PhysicsFeature::PhysicsActor>());
    if (self == nullptr)
    {
        // the entity has no handle, staged or in a table. The init of a body or collider component
        // ensures a handle, and a fresh handle queues everything, so this mark is covered by that build
        return;
    }

    // the init of a handle queues it with everything marked, and the drain clears the mark when it takes
    // the entity out of the queue, so only an empty mark means the entity has to be queued
    if (self->pending == 0)
    {
        PhysicsManager::Instance()->rebuildQueue.Append(entity);
    }

    self->pending |= pending;
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::MarkShapeChanged(Game::World* world, Game::Entity entity)
{
    if (entity == Game::Entity::Invalid() || !world->HasComponent<PhysicsFeature::PhysicsActor>(entity))
        return;

    PhysicsManager::Mark(world, entity, PendingShape);
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::MarkBodyChanged(Game::World* world, Game::Entity entity)
{
    PhysicsManager::Mark(world, entity, PendingBody | PendingShape);
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::MarkPoseChanged(Game::World* world, Game::Entity entity)
{
    PhysicsManager::Mark(world, entity, PendingPose);
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::MarkCharacterChanged(Game::World* world, Game::Entity entity)
{
    PhysicsManager::Mark(world, entity, PendingController);
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::MarkJointChanged(Game::World* world, Game::Entity entity)
{
    PhysicsManager::Mark(world, entity, PendingJoint);
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::MarkComponentChange(Game::World* world, Game::Entity entity, Game::ComponentId component)
{
    if (component == Game::GetComponentId<PhysicsFeature::PhysicsResource>() ||
        component == Game::GetComponentId<PhysicsFeature::Rigidbody>() ||
        component == Game::GetComponentId<PhysicsFeature::StaticBody>())
    {
        PhysicsManager::MarkBodyChanged(world, entity);
        return;
    }

    if (component == Game::GetComponentId<PhysicsFeature::BoxCollider>() ||
        component == Game::GetComponentId<PhysicsFeature::SphereCollider>() ||
        component == Game::GetComponentId<PhysicsFeature::CapsuleCollider>() ||
        component == Game::GetComponentId<PhysicsFeature::PlaneCollider>() ||
        component == Game::GetComponentId<PhysicsFeature::MeshCollider>() ||
        component == Game::GetComponentId<PhysicsFeature::HeightFieldCollider>() ||
        component == Game::GetComponentId<PhysicsFeature::TriggerVolume>())
    {
        PhysicsManager::MarkShapeChanged(world, entity);
        return;
    }

    if (component == Game::GetComponentId<PhysicsFeature::Character>())
    {
        PhysicsManager::MarkCharacterChanged(world, entity);
        return;
    }

    if (component == Game::GetComponentId<PhysicsFeature::FixedJoint>() ||
        component == Game::GetComponentId<PhysicsFeature::DistanceJoint>() ||
        component == Game::GetComponentId<PhysicsFeature::HingeJoint>() ||
        component == Game::GetComponentId<PhysicsFeature::D6Joint>())
    {
        PhysicsManager::MarkJointChanged(world, entity);
        return;
    }

    if (component == Game::GetComponentId<Game::Position>() ||
        component == Game::GetComponentId<Game::Orientation>() ||
        component == Game::GetComponentId<Game::HTransform>())
    {
        PhysicsManager::MarkPoseChanged(world, entity);
    }
    else if (component == Game::GetComponentId<Game::Scale>())
    {
        // the entity scale sizes the collider geometry, so the shapes rebuild on top of the pose move
        PhysicsManager::MarkPoseChanged(world, entity);
        PhysicsManager::MarkShapeChanged(world, entity);
    }
}

//------------------------------------------------------------------------------
/**
    True if the actor is a rigid body, which covers both the kinematic and the dynamic actor type.
*/
static bool
ActorIsDynamic(Physics::ActorId id)
{
    physx::PxActor* pxActor = Physics::ActorContext::GetActor(id).actor;
    return pxActor != nullptr && pxActor->is<physx::PxRigidBody>();
}

//------------------------------------------------------------------------------
/**
    Converts from pxshape to our internal collider type enum
*/
static Physics::ColliderType
ShapeColliderType(physx::PxShape const* pxShape)
{
    if (pxShape == nullptr)
        return (Physics::ColliderType)-1;

    switch (pxShape->getGeometry().getType())
    {
    case physx::PxGeometryType::eBOX:
        return Physics::ColliderType_Box;
    case physx::PxGeometryType::eSPHERE:
        return Physics::ColliderType_Sphere;
    case physx::PxGeometryType::eCAPSULE:
        return Physics::ColliderType_Capsule;
    case physx::PxGeometryType::ePLANE:
        return Physics::ColliderType_Plane;
    case physx::PxGeometryType::eHEIGHTFIELD:
        return Physics::ColliderType_HeightField;
    case physx::PxGeometryType::eCONVEXMESH:
    case physx::PxGeometryType::eTRIANGLEMESH:
        return Physics::ColliderType_Mesh;
    default:
        return (Physics::ColliderType)-1;
    }
}

//------------------------------------------------------------------------------
/**
    True if the entity still has the collider component matching a physx shape of this type.
*/
static bool
HasColliderOfType(Game::World* world, Game::Entity entity, int colliderClass)
{
    switch (colliderClass)
    {
    case Physics::ColliderType_Box:
        return world->HasComponent<PhysicsFeature::BoxCollider>(entity);
    case Physics::ColliderType_Sphere:
        return world->HasComponent<PhysicsFeature::SphereCollider>(entity);
    case Physics::ColliderType_Capsule:
        return world->HasComponent<PhysicsFeature::CapsuleCollider>(entity);
    case Physics::ColliderType_Plane:
        return world->HasComponent<PhysicsFeature::PlaneCollider>(entity);
    case Physics::ColliderType_Mesh:
        return world->HasComponent<PhysicsFeature::MeshCollider>(entity);
    case Physics::ColliderType_HeightField:
        return world->HasComponent<PhysicsFeature::HeightFieldCollider>(entity);
    }

    return false;
}

//------------------------------------------------------------------------------
/**
    True when a shape name held by a handle still names the shape its entity built. 
*/
static bool
ShapeBelongsTo(Physics::ShapeId id, Game::Entity entity)
{
    if (!Physics::ActorContext::IsValidShape(id))
        return false;

    return Physics::ActorContext::GetShape(id).userData == (uint64_t)Ids::Id64(entity);
}

//------------------------------------------------------------------------------
/**
*/
static Physics::ShapeId
FindShapeForEntity(Physics::ActorId actorId, Game::Entity entity)
{
    Physics::Actor const& actor = Physics::ActorContext::GetActor(actorId);
    uint64_t const userData = (uint64_t)Ids::Id64(entity);

    for (Physics::ShapeId const shapeId : actor.shapes)
    {
        if (!Physics::ActorContext::IsValidShape(shapeId))
            continue;

        if (Physics::ActorContext::GetShape(shapeId).userData == userData)
            return shapeId;
    }

    return Physics::ShapeId(Ids::InvalidId32);
}

//------------------------------------------------------------------------------
/**
    The collider components. An entity is only allowed one of them, so this is
    the list both the component inits assert against and the caller that asks for one reads.
*/
static Util::FixedArray<Game::ComponentId> const&
ColliderComponents()
{
    static Util::FixedArray<Game::ComponentId> colliders;
    if (colliders.IsEmpty())
    {
        colliders.SetSize(6);
        colliders[0] = Game::GetComponentId<PhysicsFeature::BoxCollider>();
        colliders[1] = Game::GetComponentId<PhysicsFeature::SphereCollider>();
        colliders[2] = Game::GetComponentId<PhysicsFeature::CapsuleCollider>();
        colliders[3] = Game::GetComponentId<PhysicsFeature::PlaneCollider>();
        colliders[4] = Game::GetComponentId<PhysicsFeature::MeshCollider>();
        colliders[5] = Game::GetComponentId<PhysicsFeature::HeightFieldCollider>();
    }

    return colliders;
}

//------------------------------------------------------------------------------
/**
*/
MemDb::TableSignature const&
PhysicsManager::ColliderSignature()
{
    static MemDb::TableSignature signature(ColliderComponents());
    return signature;
}

//------------------------------------------------------------------------------
/**
    True when the entity has any of the collider components.
*/
bool
PhysicsManager::HasCollider(Game::World* world, Game::Entity entity)
{
    Game::EntityMapping const mapping = world->GetEntityMapping(entity);
    MemDb::TableSignature const& signature = world->GetDatabase()->GetTable(mapping.table).GetSignature();
    return MemDb::TableSignature::HasAny(signature, PhysicsManager::ColliderSignature());
}

//------------------------------------------------------------------------------
/**
    True when the component is one of the collider components. The signature only has the collider bits set, so a
    bit test against it is the membership test.
*/
bool
PhysicsManager::IsColliderComponent(Game::ComponentId component)
{
    return PhysicsManager::ColliderSignature().IsSet(component);
}

//------------------------------------------------------------------------------
/**
    True when the entity has a collider component other than this one.
*/
static bool
HasOtherCollider(Game::World* world, Game::Entity entity, Game::ComponentId component)
{
    Game::EntityMapping const mapping = world->GetEntityMapping(entity);
    MemDb::TableSignature const& signature = world->GetDatabase()->GetTable(mapping.table).GetSignature();
    for (Game::ComponentId const collider : ColliderComponents())
    {
        if (collider != component && signature.IsSet(collider))
            return true;
    }

    return false;
}

//------------------------------------------------------------------------------
/**
*/
Physics::ShapeId
PhysicsManager::GetShapeForEntity(Game::World* world, Game::Entity entity)
{
    if (entity == Game::Entity::Invalid() || !world->IsValid(entity))
        return Physics::ShapeId(Ids::InvalidId32);

    if (!world->HasComponent<PhysicsFeature::PhysicsActor>(entity))
        return Physics::ShapeId(Ids::InvalidId32);

    PhysicsFeature::PhysicsActor handle = world->GetComponent<PhysicsFeature::PhysicsActor>(entity);
    Physics::ShapeId const shape(handle.shapeId);
    if (ShapeBelongsTo(shape, entity))
        return shape;

    Physics::ActorId actor = ResolveActorHandle(world, entity);
    if (actor.id == Ids::InvalidId32)
    {
        Game::Entity const body = ResolveBodyEntity(world, entity);
        if (body != Game::Entity::Invalid() && world->IsValid(body))
            actor = ResolveActorHandle(world, body);
    }

    if (actor.id == Ids::InvalidId32)
        return Physics::ShapeId(Ids::InvalidId32);

    Physics::ShapeId const found = FindShapeForEntity(actor, entity);
    if (!Physics::ActorContext::IsValidShape(found))
        return found;

    handle.shapeId = found.id;
    world->SetComponent(entity, handle);
    return found;
}

//------------------------------------------------------------------------------
/**
*/
static void
ClearShapeField(Game::World* world, Game::Entity entity)
{
    if (entity == Game::Entity::Invalid() || !world->IsValid(entity))
        return;

    if (!world->HasComponent<PhysicsFeature::PhysicsActor>(entity))
        return;

    PhysicsFeature::PhysicsActor handle = world->GetComponent<PhysicsFeature::PhysicsActor>(entity);
    handle.shapeId = Ids::InvalidId32;
    world->SetComponent(entity, handle);
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::ReleaseShapeForEntity(Game::World* world, Game::Entity entity)
{
    if (entity == Game::Entity::Invalid() || !world->IsValid(entity))
        return;

    if (!world->HasComponent<PhysicsFeature::PhysicsActor>(entity))
    {
        // the handle is gone with the entity, which is the case when the entity is deleted. Its decay queues the
        // walk for the body the shape was attached to, so the shape is not lost
        PhysicsManager::Mark(world, entity, PendingShape | PendingStructural);
        return;
    }

    PhysicsFeature::PhysicsActor handle = world->GetComponent<PhysicsFeature::PhysicsActor>(entity);
    Physics::ShapeId const shape(handle.shapeId);
    if (ShapeBelongsTo(shape, entity))
    {
        if (world->HasComponent<PhysicsFeature::Character>(entity))
            return;

        Physics::ActorContext::RemoveShape(shape);
        handle.shapeId = Ids::InvalidId32;
        world->SetComponent(entity, handle);
        return;
    }

    PhysicsManager::Mark(world, entity, PendingShape | PendingStructural);
}

//------------------------------------------------------------------------------
/**
    Releases the shapes of an actor whose collider component is gone, or whose collider entity has
    been moved to another body. Shapes that came along with an actor resource are not tracked by the
    actor and are left alone. This is the fallback for an entity whose handle cannot name the shape it
    built; an entity whose handle can name it releases that shape by itself, on the decay of its component.
*/
static void
GarbageCollectShapes(Game::World* world, Game::Entity bodyEntity, Physics::ActorId actorId)
{
    Physics::Actor& actor = Physics::ActorContext::GetActor(actorId);

    // releasing a shape swaps the last shape the actor tracks into the freed slot, so the index is
    // stepped back to make sure that one is looked at too
    for (IndexT i = 0; i < actor.shapes.Size(); i++)
    {
        Physics::ShapeId const shapeId = actor.shapes[i];
        if (!Physics::ActorContext::IsValidShape(shapeId))
            continue;

        Physics::Shape const& shape = Physics::ActorContext::GetShape(shapeId);
        int const colliderType = ShapeColliderType(shape.shape);
        if (colliderType < 0)
            continue;

        Game::Entity const owner = Game::Entity::FromId((Ids::Id32)shape.userData);
        if (owner == Game::Entity::Invalid() || !world->IsValid(owner)
            || !HasColliderOfType(world, owner, colliderType)
            || ResolveBodyEntity(world, owner) != bodyEntity)
        {
            // A character's shape belongs to its controller, which is the only thing that can release it
            if (world->HasComponent<PhysicsFeature::Character>(owner))
                continue;

            Physics::ActorContext::RemoveShape(shapeId);
            ClearShapeField(world, owner);
            --i;
        }
    }
}

//------------------------------------------------------------------------------
/**
    Queues the entities whose shapes hang off an actor which is about to be released, so that their
    shapes get built again on whichever actor they end up on. Only shapes built from a collider
    description are tracked by the actor, and those are the only ones owned by an entity.
*/
static void
MarkOwnedShapes(Game::World* world, Physics::ActorId actorId)
{
    Physics::Actor const& actor = Physics::ActorContext::GetActor(actorId);
    for (Physics::ShapeId const shapeId : actor.shapes)
    {
        if (!Physics::ActorContext::IsValidShape(shapeId))
            continue;

        Game::Entity const owner = Game::Entity::FromId((Ids::Id32)Physics::ActorContext::GetShape(shapeId).userData);
        PhysicsManager::Mark(world, owner, PendingShape);
    }
}

//------------------------------------------------------------------------------
/**
    Queues the entities whose joints are attached to an actor which is about to be released. Releasing the
    actor releases the joints on either side of it, and their owners build them again once there are actors
    on both sides again.
*/
static void
MarkAttachedJoints(Game::World* world, Physics::ActorId actorId)
{
    Physics::Actor const& actor = Physics::ActorContext::GetActor(actorId);
    for (Physics::ConstraintId const jointId : actor.joints)
    {
        Game::Entity const owner = Game::Entity::FromId((Ids::Id64)Physics::JointContext::GetJoint(jointId).desc.userData);
        PhysicsManager::Mark(world, owner, PendingJoint);
    }
}

//------------------------------------------------------------------------------
/**
    The transform from an entity into the space of the body it hangs off, which is the entity local
    transforms from the body down to the entity. The body itself is the identity.
*/
static Math::transform
TransformToBody(Game::World* world, Game::Entity entity, Game::Entity bodyEntity)
{
    Math::transform result;
    Game::Entity current = entity;
    while (current != bodyEntity && current != Game::Entity::Invalid())
    {
        if (!world->HasComponent<Game::HTransform>(current))
        {
            break;
        }

        Game::HTransform const& ht = world->GetComponent<Game::HTransform>(current);
        result = Math::transform(ht.localPosition, ht.localOrientation) * result;
        current = ht.parent;
    }
    return result;
}

//------------------------------------------------------------------------------
/**
*/
static void
BuildActorFromPhysicsResource(Game::World* world, Game::Entity entity, PhysicsFeature::PhysicsActor& self)
{
    Physics::ActorId const current = GetValidateActorId(entity, self);
    if (current.id != Ids::InvalidId32 && Physics::ActorContext::GetActor(current).res != Physics::ActorResourceId::Invalid())
        return;

    if (current.id != Ids::InvalidId32)
    {
        // the entity went from a described body to a resource driven one, which is a different kind
        MarkOwnedShapes(world, current);
        MarkAttachedJoints(world, current);
        Physics::DestroyActorInstance(current);
    }

    PhysicsFeature::PhysicsResource const actor = world->GetComponent<PhysicsFeature::PhysicsResource>(entity);

    // the resource is an actor URN, the entity is left without an actor if it is anything else
    IO::Path const resource = IO::Path::Parse(actor.resource.Value());
    if (!resource.IsFile() || resource.GetType() != "phys")
    {
        n_warning("PhysicsManager: '%s' is not an actor URN (folder:file:phys)\n", actor.resource.Value());
        self.actorId = Ids::InvalidId32;
        self.body = Game::Entity::Invalid();
        return;
    }

    Math::transform const worldTransform(
        world->GetComponent<Game::Position>(entity),
        world->GetComponent<Game::Orientation>(entity),
        world->GetComponent<Game::Scale>(entity)
    );

    Resources::ResourceId resId = Resources::CreateResource(resource, "PHYS", nullptr, nullptr, { .immediate = true });
    Physics::ActorId const actorid = Physics::CreateActorInstance(
        resId, worldTransform, (Physics::ActorType)actor.actorType, Ids::Id64(entity), PhysicsFeatureUnit::Instance()->SceneForWorld(world));
    self.actorId = actorid.id;
    self.body = entity;

    if ((int)actor.actorType == Physics::Kinematic)
    {
        world->AddComponent<PhysicsFeature::IsKinematic>(entity);
    }

    if (Physics::ActorContext::IsValid(actorid))
    {
        if (world->HasComponent<Game::Velocity>(entity))
        {
            Physics::ActorContext::SetLinearVelocity(actorid, world->GetComponent<Game::Velocity>(entity));
        }
        if (world->HasComponent<Game::AngularVelocity>(entity))
        {
            Physics::ActorContext::SetAngularVelocity(actorid, world->GetComponent<Game::AngularVelocity>(entity));
        }
        // fixme, this should be configured, just brute force it for now
        Physics::ActorContext::SetCollisionFeedback(actorid, Physics::CollisionFeedback_Full);
    }
}

//------------------------------------------------------------------------------
/**
*/
static void
BuildRigidbody(Game::World* world, Game::Entity entity, PhysicsFeature::PhysicsActor& actor)
{
    PhysicsFeature::Rigidbody const body = world->GetComponent<PhysicsFeature::Rigidbody>(entity);

    Physics::BodyDescription desc;
    desc.type = (Physics::ActorType)body.actorType;
    desc.scene = PhysicsFeatureUnit::Instance()->SceneForWorld(world);
    desc.mass = body.mass;
    desc.linearDamping = body.linearDamping;
    desc.angularDamping = body.angularDamping;
    desc.useGravity = body.useGravity;
    desc.ccd = body.ccd;
    desc.collisionGroup = body.collisionGroup;
    desc.feedback = (Physics::CollisionFeedback)body.collisionFeedback;
    desc.axisLock = body.axisLock;
    desc.userData = (uint64_t)Ids::Id64(entity);
    desc.transform = Math::transform(
        world->GetComponent<Game::Position>(entity),
        world->GetComponent<Game::Orientation>(entity),
        Math::_plus1
    );

    bool const wantDynamic = body.actorType != PhysicsFeature::ActorType::Static;
    Physics::ActorId current = GetValidateActorId(entity, actor);

    if (current.id != Ids::InvalidId32)
    {
        bool const isResourceActor = Physics::ActorContext::GetActor(current).res != Physics::ActorResourceId::Invalid();

        if (isResourceActor || ActorIsDynamic(current) != wantDynamic)
        {
            // PhysX cannot turn a static actor into a rigid body, and a resource driven actor is not
            // a described one, so the actor is released and built again below
            MarkOwnedShapes(world, current);
            MarkAttachedJoints(world, current);
            Physics::DestroyActorInstance(current);
            current = Physics::ActorId(Ids::InvalidId32);
        }
    }

    if (current.id == Ids::InvalidId32)
    {
        actor.actorId = Physics::ActorContext::CreateActor(desc).id;

        if (world->HasComponent<Game::Velocity>(entity))
            Physics::ActorContext::SetLinearVelocity(Physics::ActorId(actor.actorId), world->GetComponent<Game::Velocity>(entity));
        if (world->HasComponent<Game::AngularVelocity>(entity))
            Physics::ActorContext::SetAngularVelocity(Physics::ActorId(actor.actorId), world->GetComponent<Game::AngularVelocity>(entity));
    }
    else
    {
        Physics::ActorContext::UpdateBody(current, desc);
    }

    actor.body = entity;
}

//------------------------------------------------------------------------------
/**
*/
static void
BuildStaticBody(Game::World* world, Game::Entity entity, PhysicsFeature::PhysicsActor& actor)
{
    PhysicsFeature::StaticBody const body = world->GetComponent<PhysicsFeature::StaticBody>(entity);

    Physics::BodyDescription desc;
    desc.type = Physics::Static;
    desc.scene = PhysicsFeatureUnit::Instance()->SceneForWorld(world);
    desc.collisionGroup = body.collisionGroup;
    desc.feedback = (Physics::CollisionFeedback)body.collisionFeedback;
    desc.userData = (uint64_t)Ids::Id64(entity);
    desc.transform = Math::transform(
        world->GetComponent<Game::Position>(entity),
        world->GetComponent<Game::Orientation>(entity),
        Math::_plus1
    );

    Physics::ActorId current = GetValidateActorId(entity, actor);

    if (current.id != Ids::InvalidId32)
    {
        Physics::Actor& actor = Physics::ActorContext::GetActor(current);

        if (actor.res != Physics::ActorResourceId::Invalid() || ActorIsDynamic(current))
        {
            MarkOwnedShapes(world, current);
            MarkAttachedJoints(world, current);
            Physics::DestroyActorInstance(current);
            current = Physics::ActorId(Ids::InvalidId32);
        }
    }

    if (current.id == Ids::InvalidId32)
    {
        actor.actorId = Physics::ActorContext::CreateActor(desc).id;
    }
    else
    {
        Physics::ActorContext::UpdateBody(current, desc);
    }

    actor.body = entity;
}

//------------------------------------------------------------------------------
/**
*/
static bool
BuildCollider(Game::World* world, Game::Entity entity, PhysicsFeature::PhysicsActor& actor, Physics::ColliderDescription& desc)
{
    if (world->HasComponent<PhysicsFeature::TriggerVolume>(entity))
    {
        PhysicsFeature::TriggerVolume const volume = world->GetComponent<PhysicsFeature::TriggerVolume>(entity);
        desc.isTrigger = true;
        desc.mask = volume.mask;
        desc.reportExit = volume.reportExit;
    }

    Game::Entity const bodyEntity = ResolveBodyEntity(world, entity);
    if (bodyEntity == Game::Entity::Invalid())
        return false;

    uint64_t const userData = (uint64_t)Ids::Id64(entity);

    if (actor.body != bodyEntity)
    {
        Physics::ShapeId stale(actor.shapeId);
        if (ShapeBelongsTo(stale, entity))
        {
            Physics::ActorContext::RemoveShape(stale);
            // the shape is gone, so the handle names nothing until the shape is built on the new actor
            actor.shapeId = Ids::InvalidId32;
        }
        actor.body = bodyEntity;
    }

    Physics::ActorId const actorId = (bodyEntity == entity)
        ? GetValidateActorId(entity, actor)
        : ResolveActorHandle(world, bodyEntity);
    if (actorId.id == Ids::InvalidId32)
    {
        // the body of this entity is rebuilt by its own pass in the same queue, which may not have run
        // yet. Stay queued and try again
        return true;
    }

    // the shape pose is the collider offset composed with the entity local transforms from the body down to the collider
    if (entity != bodyEntity)
    {
        desc.transform = TransformToBody(world, entity, bodyEntity) * desc.transform;
    }

    // the collider shape is sized by the entity's scale: PhysX actors and shape poses carry no
    // scale at all, so the scale chain from the body down to this collider, and the body's own
    // scale, rides the shape desc into the cooked geometry
    Math::vec3 shapeScale = Math::_plus1;
    {
        Game::Entity current = entity;
        while (current != bodyEntity && current != Game::Entity::Invalid())
        {
            if (!world->HasComponent<Game::HTransform>(current))
                break;
            Game::HTransform const& ht = world->GetComponent<Game::HTransform>(current);
            shapeScale = shapeScale * ht.localScale;
            current = ht.parent;
        }
    }
    if (world->HasComponent<Game::Scale>(bodyEntity))
    {
        Game::Scale const bodyScale = world->GetComponent<Game::Scale>(bodyEntity);
        shapeScale = shapeScale * Math::vec3(bodyScale.x, bodyScale.y, bodyScale.z);
    }
    desc.scale = shapeScale;

    desc.userData = userData;

    Physics::ShapeId shape(actor.shapeId);
    if (!ShapeBelongsTo(shape, entity))
        shape = FindShapeForEntity(actorId, entity);

    if (!Physics::ActorContext::IsValidShape(shape))
    {
        Physics::ShapeId const id = Physics::ActorContext::AddShape(actorId, desc);
        if (!Physics::ActorContext::IsValidShape(id))
        {
            // the geometry could not be built, most likely a resource which has not arrived yet or
            // a wrong path. Nothing polls for it, whoever streams the content pings this entity when
            // the resource is ready
            n_warning("PhysicsManager: collider geometry '%s' could not be built, it is either still streaming or the path is wrong\n", desc.resource.Value());
            return false;
        }
        shape = id;
    }
    else if (!Physics::ActorContext::UpdateShape(shape, desc))
    {
        n_warning("PhysicsManager: collider geometry '%s' could not be rebuilt, it is either still streaming or the path is wrong\n", desc.resource.Value());
        return false;
    }

    if (shape.id != actor.shapeId)
    {
        actor.shapeId = shape.id;
        world->SetComponent(entity, actor);
    }

    return false;
}

//------------------------------------------------------------------------------
/**
*/
static bool
BuildBoxCollider(Game::World* world, Game::Entity entity, PhysicsFeature::PhysicsActor& actor)
{
    PhysicsFeature::BoxCollider collider = world->GetComponent<PhysicsFeature::BoxCollider>(entity);

    Physics::ColliderDescription desc;
    desc.type = Physics::ColliderType_Box;
    desc.materialId = Physics::LookupMaterial(collider.material);
    desc.transform = Math::transform(collider.localPosition, collider.localOrientation);
    desc.boxExtents = collider.extents;

    return BuildCollider(world, entity, actor, desc);
}

//------------------------------------------------------------------------------
/**
*/
static bool
BuildSphereCollider(Game::World* world, Game::Entity entity, PhysicsFeature::PhysicsActor& actor)
{
    PhysicsFeature::SphereCollider collider = world->GetComponent<PhysicsFeature::SphereCollider>(entity);

    Physics::ColliderDescription desc;
    desc.type = Physics::ColliderType_Sphere;
    desc.materialId = Physics::LookupMaterial(collider.material);
    desc.transform = Math::transform(collider.localPosition, collider.localOrientation);
    desc.sphereRadius = collider.radius;

    return BuildCollider(world, entity, actor, desc);
}

//------------------------------------------------------------------------------
/**
*/
static bool
BuildCapsuleCollider(Game::World* world, Game::Entity entity, PhysicsFeature::PhysicsActor& actor)
{
    PhysicsFeature::CapsuleCollider collider = world->GetComponent<PhysicsFeature::CapsuleCollider>(entity);

    Physics::ColliderDescription desc;
    desc.type = Physics::ColliderType_Capsule;
    desc.materialId = Physics::LookupMaterial(collider.material);
    desc.transform = Math::transform(collider.localPosition, collider.localOrientation);
    desc.capsuleRadius = collider.radius;
    desc.capsuleHalfHeight = collider.halfHeight;

    return BuildCollider(world, entity, actor, desc);
}

//------------------------------------------------------------------------------
/**
*/
static bool
BuildPlaneCollider(Game::World* world, Game::Entity entity, PhysicsFeature::PhysicsActor& actor)
{
    PhysicsFeature::PlaneCollider collider = world->GetComponent<PhysicsFeature::PlaneCollider>(entity);

    Physics::ColliderDescription desc;
    desc.type = Physics::ColliderType_Plane;
    desc.materialId = Physics::LookupMaterial(collider.material);
    desc.transform = Math::transform(collider.localPosition, collider.localOrientation);

    return BuildCollider(world, entity, actor, desc);
}

//------------------------------------------------------------------------------
/**
*/
static bool
BuildMeshCollider(Game::World* world, Game::Entity entity, PhysicsFeature::PhysicsActor& actor)
{
    PhysicsFeature::MeshCollider collider = world->GetComponent<PhysicsFeature::MeshCollider>(entity);

    Physics::ColliderDescription desc;
    desc.type = Physics::ColliderType_Mesh;
    desc.materialId = Physics::LookupMaterial(collider.material);
    desc.transform = Math::transform(collider.localPosition, collider.localOrientation);
    desc.resource = collider.resource;
    desc.primGroup = collider.primGroup;
    desc.topology = (Physics::MeshTopology)collider.topology;

    return BuildCollider(world, entity, actor, desc);
}

//------------------------------------------------------------------------------
/**
*/
static bool
BuildHeightFieldCollider(Game::World* world, Game::Entity entity, PhysicsFeature::PhysicsActor& actor)
{
    PhysicsFeature::HeightFieldCollider collider = world->GetComponent<PhysicsFeature::HeightFieldCollider>(entity);

    Physics::ColliderDescription desc;
    desc.type = Physics::ColliderType_HeightField;
    desc.materialId = Physics::LookupMaterial(collider.material);
    desc.transform = Math::transform(collider.localPosition, collider.localOrientation);
    desc.resource = collider.resource;
    desc.heightRange = collider.heightRange;
    desc.targetSizeX = collider.targetSizeX;
    desc.targetSizeY = collider.targetSizeY;

    return BuildCollider(world, entity, actor, desc);
}

//------------------------------------------------------------------------------
/**
    Pushes the transform of the entity onto its actor. Only needed for bodies which are not pushed by
    the poll processors, which is everything that rests where it was put.
*/
static void
PushActorPose(Game::World* world, Game::Entity entity, Physics::ActorId actorId)
{
    Physics::ActorContext::SetPositionOrientation(
        actorId, world->GetComponent<Game::Position>(entity), world->GetComponent<Game::Orientation>(entity));
}

//------------------------------------------------------------------------------
/**
    The center PhysX wants on the desc, from the entity's Position, which is the foot of the character.
    The foot is the bottom of the shape, so the center is half the shape above it.
*/
static Math::vec3
CharacterCenter(Game::World* world, Game::Entity entity, PhysicsFeature::Character const& character)
{
    Math::vec3 const position = world->GetComponent<Game::Position>(entity);

    float const halfHeight = (character.shape == PhysicsFeature::CharacterShape::Capsule)
        ? character.radius + character.height * 0.5f
        : character.extents.y;

    return position + Math::vec3(0.0f, halfHeight, 0.0f);
}

//------------------------------------------------------------------------------
/**
*/
static void
OnCharacterHit(Physics::CharacterHitEvent const& event)
{
    if (!Physics::CharacterContext::IsValid(event.character))
        return;

    Game::World* world = Game::GetWorld(WORLD_DEFAULT);
    Game::Entity const entity = Game::Entity::FromId((Ids::Id32)Physics::CharacterContext::GetCharacter(event.character).userData);
    if (!world->IsValid(entity))
        return;

    PhysicsFeature::CharacterHitEventMessage::Send(entity, event);
}

//------------------------------------------------------------------------------
/**
    Builds the controller of an entity from its component. A controller reads its shape parameters when
    it is created and cannot be given new ones afterwards, so a change to the shape means releasing this
    controller and making another one.
*/
static void
BuildCharacter(Game::World* world, Game::Entity entity, PhysicsFeature::PhysicsActor& actor)
{
    PhysicsFeature::Character character = world->GetComponent<PhysicsFeature::Character>(entity);

    if (Physics::CharacterContext::IsValid(character.characterId))
        Physics::CharacterContext::DestroyCharacter(character.characterId);

    Physics::CharacterCreateInfo info;
    info.type = (character.shape == PhysicsFeature::CharacterShape::Box) ? Physics::ColliderType_Box : Physics::ColliderType_Capsule;
    info.slopeLimit = character.slopeLimit;
    info.slideOnSlopes = character.slideOnSlopes;
    info.contactOffset = character.contactOffset;
    info.stepOffset = character.stepOffset;
    info.materialId = Physics::LookupMaterial(character.material);
    info.collisionGroup = character.collisionGroup;
    info.collisionMask = character.collisionMask;
    info.reportCallback = &OnCharacterHit;
    info.userData = (uint64_t)Ids::Id64(entity);

    if (info.type == Physics::ColliderType_Box)
    {
        info.box.halfExtents.x = character.extents.x;
        info.box.halfExtents.y = character.extents.y;
        info.box.halfExtents.z = character.extents.z;
    }
    else
    {
        info.capsule.radius = character.radius;
        info.capsule.height = character.height;
        info.capsule.constrainClimbing = character.constrainClimbing;
    }

    Physics::CharacterId const controller = Physics::CharacterContext::CreateCharacter(
        CharacterCenter(world, entity, character), info, PhysicsFeatureUnit::Instance()->SceneForWorld(world));

    if (controller.id == Ids::InvalidId32)
        return;

    character.characterId = controller;
    world->SetComponent(entity, character);

    // The controller owns its actor, but the handle names it, which is what makes a character a body to
    // the rest of the feature: the queries, the contact callbacks and the script api all resolve it the
    // way they resolve any other body
    Physics::Character const& record = Physics::CharacterContext::GetCharacter(controller);
    actor.actorId = record.actor.id;
    actor.shapeId = record.shape.id;
    actor.body = entity;
}

//------------------------------------------------------------------------------
/**
    The joint a joint component names, or invalid when the id names nothing or a joint of another entity,
    which is the case for a component copied from another world.
*/
static Physics::ConstraintId
ResolveJoint(Game::Entity entity, uint32_t jointId)
{
    Physics::ConstraintId const id(jointId);
    if (!Physics::JointContext::IsValid(id) || Physics::JointContext::GetJoint(id).desc.userData != (uint64_t)Ids::Id64(entity))
    {
        return Physics::ConstraintId();
    }
    return id;
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::ReleaseJoint(Game::Entity entity, uint32_t jointId)
{
    Physics::ConstraintId const id = ResolveJoint(entity, jointId);
    if (id.id != Ids::InvalidId32)
    {
        Physics::JointContext::DestroyJoint(id);
    }
}

//------------------------------------------------------------------------------
/**
    The body a joint on the entity is held by: the entity itself when it is a body of any kind, otherwise
    the body it hangs off as a collider.
*/
static Game::Entity
ResolveJointBody(Game::World* world, Game::Entity entity)
{
    if (world->HasComponent<PhysicsFeature::PhysicsResource>(entity))
    {
        return entity;
    }
    return ResolveBodyEntity(world, entity);
}

//------------------------------------------------------------------------------
/**
    The rotation of a joint frame whose X axis is the axis and whose Y axis is the part of the secondary axis
    at a right angle to it. A zero axis is X, and a secondary axis along the axis is replaced by whichever of
    Y and Z is further from it.
*/
static Math::quat
JointRotation(Math::vec3 const& axis, Math::vec3 const& secondary)
{
    Math::vec3 const x = Math::length(axis) > 0.0001f ? Math::normalize(axis) : Math::vec3(1.0f, 0.0f, 0.0f);

    Math::vec3 y = secondary - x * Math::dot(secondary, x);
    if (Math::length(y) < 0.0001f)
    {
        Math::vec3 const fallback = Math::abs(x.y) < 0.9f ? Math::vec3(0.0f, 1.0f, 0.0f) : Math::vec3(0.0f, 0.0f, 1.0f);
        y = fallback - x * Math::dot(fallback, x);
    }
    y = Math::normalize(y);
    Math::vec3 const z = Math::cross(x, y);

    // the rows of a rotation matrix are the axes it rotates X, Y and Z onto
    Math::mat4 const basis(Math::vec4(x, 0.0f), Math::vec4(y, 0.0f), Math::vec4(z, 0.0f), Math::vec4(0.0f, 0.0f, 0.0f, 1.0f));
    return Math::normalize(Math::rotationmatrix(basis));
}

//------------------------------------------------------------------------------
/**
    Where a joint component puts its joint. Every joint type has one, but each reads it from its own fields.
*/
struct JointPlacement
{
    /// the joint frame in the local space of the joint entity
    Math::transform frame;
    /// whether the connected frame is put where the joint frame is when the joint is built
    bool autoConnectedAnchor = true;
    /// the origin of the connected frame in the local space of the connected entity, or in world space
    Math::vec3 connectedAnchor;
};

//------------------------------------------------------------------------------
/**
    A fixed joint holds the bodies the way they are to each other when it is built, so where the joint is
    does not matter to it.
*/
static JointPlacement
DescribeJoint(PhysicsFeature::FixedJoint const&, Physics::JointDescription& desc)
{
    desc.type = Physics::JointType_Fixed;
    return JointPlacement();
}

//------------------------------------------------------------------------------
/**
*/
static JointPlacement
DescribeJoint(PhysicsFeature::DistanceJoint const& joint, Physics::JointDescription& desc)
{
    desc.type = Physics::JointType_Distance;
    desc.distance.minDistance = joint.minDistance;
    desc.distance.maxDistance = joint.maxDistance;
    desc.distance.stiffness = joint.stiffness;
    desc.distance.damping = joint.damping;
    desc.distance.tolerance = joint.tolerance;

    JointPlacement placement;
    placement.frame = Math::transform(joint.anchor);
    placement.autoConnectedAnchor = joint.autoConnectedAnchor;
    placement.connectedAnchor = joint.connectedAnchor;
    return placement;
}

//------------------------------------------------------------------------------
/**
    The spring and the motor are one drive in the physics layer, and the motor replaces the spring when both
    are on.
*/
static JointPlacement
DescribeJoint(PhysicsFeature::HingeJoint const& joint, Physics::JointDescription& desc)
{
    desc.type = Physics::JointType_Hinge;
    desc.hinge.limitEnabled = joint.useLimits;
    desc.hinge.lowerLimit = Math::deg2rad(joint.lowerLimit);
    desc.hinge.upperLimit = Math::deg2rad(joint.upperLimit);
    desc.hinge.limitBounce = joint.bounciness;

    if (joint.useSpring && !joint.useMotor)
    {
        desc.hinge.stiffness = joint.spring;
        desc.hinge.damping = joint.damper;
        desc.hinge.targetAngle = Math::deg2rad(joint.targetAngle);
    }

    desc.hinge.motorEnabled = joint.useMotor;
    desc.hinge.motorVelocity = Math::deg2rad(joint.motorVelocity);
    desc.hinge.motorForce = joint.motorForce;

    JointPlacement placement;
    placement.frame = Math::transform(joint.anchor, JointRotation(joint.axis, Math::vec3(0.0f, 1.0f, 0.0f)));
    placement.autoConnectedAnchor = joint.autoConnectedAnchor;
    placement.connectedAnchor = joint.connectedAnchor;
    return placement;
}

//------------------------------------------------------------------------------
/**
*/
static JointPlacement
DescribeJoint(PhysicsFeature::D6Joint const& joint, Physics::JointDescription& desc)
{
    desc.type = Physics::JointType_D6;
    desc.d6.linearX = (Physics::JointMotion)joint.linearX;
    desc.d6.linearY = (Physics::JointMotion)joint.linearY;
    desc.d6.linearZ = (Physics::JointMotion)joint.linearZ;
    desc.d6.angularX = (Physics::JointMotion)joint.angularX;
    desc.d6.angularY = (Physics::JointMotion)joint.angularY;
    desc.d6.angularZ = (Physics::JointMotion)joint.angularZ;
    desc.d6.linearLimit = joint.linearLimit;
    desc.d6.linearLimitStiffness = joint.linearLimitStiffness;
    desc.d6.linearLimitDamping = joint.linearLimitDamping;
    desc.d6.twistLowerLimit = Math::deg2rad(joint.angularXLowerLimit);
    desc.d6.twistUpperLimit = Math::deg2rad(joint.angularXUpperLimit);
    desc.d6.swingYLimit = Math::deg2rad(joint.angularYLimit);
    desc.d6.swingZLimit = Math::deg2rad(joint.angularZLimit);

    JointPlacement placement;
    placement.frame = Math::transform(joint.anchor, JointRotation(joint.axis, joint.secondaryAxis));
    placement.autoConnectedAnchor = joint.autoConnectedAnchor;
    placement.connectedAnchor = joint.connectedAnchor;
    return placement;
}

//------------------------------------------------------------------------------
/**
    Builds, updates or releases the joint of one joint component. Returns true while the joint waits for an
    actor which is not built yet.

    The connected frame is where the joint is on the connected side when the joint is built, which is what
    makes the joint start out satisfied, and its angles start at 0. It is kept as long as the joint joins the
    same actors at the same place on its own body, because working it out again from where the bodies are
    now would move the rest pose of the joint to wherever the bodies have swung to.
*/
template <typename JOINT>
static bool
BuildJoint(Game::World* world, Game::Entity entity)
{
    JOINT joint = world->GetComponent<JOINT>(entity);

    Physics::JointDescription desc;
    JointPlacement const placement = DescribeJoint(joint, desc);
    desc.breakForce = joint.breakForce;
    desc.breakTorque = joint.breakTorque;
    desc.collideConnected = joint.collideConnected;
    desc.userData = (uint64_t)Ids::Id64(entity);

    Game::Entity const bodyEntity = ResolveJointBody(world, entity);
    Physics::ActorId const actor = bodyEntity != Game::Entity::Invalid() ? ResolveActorHandle(world, bodyEntity) : Physics::ActorId();

    // an entity which is gone takes its side of the joint with it, which is not a mistake in the content
    bool const connectedGone = joint.connectedBody != Game::Entity::Invalid() && !world->IsValid(joint.connectedBody);
    Game::Entity connectedEntity = Game::Entity::Invalid();
    Physics::ActorId connectedActor;
    if (joint.connectedBody != Game::Entity::Invalid() && !connectedGone)
    {
        connectedEntity = ResolveJointBody(world, joint.connectedBody);
        if (connectedEntity != Game::Entity::Invalid())
        {
            connectedActor = ResolveActorHandle(world, connectedEntity);
        }
    }

    char const* problem = nullptr;
    bool waiting = false;
    if (joint.broken || connectedGone)
    {
        // not built, and nothing to say about it
    }
    else if (bodyEntity == Game::Entity::Invalid())
    {
        problem = "the entity is not a body and does not hang off one";
    }
    else if (joint.connectedBody != Game::Entity::Invalid() && connectedEntity == Game::Entity::Invalid())
    {
        problem = "the connected entity is not a body and does not hang off one";
    }
    else if (connectedEntity == bodyEntity)
    {
        problem = "both sides are the same body";
    }
    else if (actor.id == Ids::InvalidId32 || (connectedEntity != Game::Entity::Invalid() && connectedActor.id == Ids::InvalidId32))
    {
        // the body is rebuilt by its own pass in the same queue, which may not have run yet
        waiting = true;
    }
    else if (!ActorIsDynamic(actor) && (connectedActor.id == Ids::InvalidId32 || !ActorIsDynamic(connectedActor)))
    {
        problem = "neither side is a dynamic body";
    }

    if (problem != nullptr)
    {
        n_warning("PhysicsManager: the joint of entity %u is not built, %s\n", (uint32_t)entity.index, problem);
    }

    Physics::ConstraintId current = ResolveJoint(entity, joint.jointId);
    if (waiting || problem != nullptr || joint.broken || connectedGone)
    {
        if (current.id != Ids::InvalidId32)
        {
            Physics::JointContext::DestroyJoint(current);
        }
        if (joint.jointId != Ids::InvalidId32)
        {
            joint.jointId = Ids::InvalidId32;
            world->SetComponent(entity, joint);
        }
        return waiting;
    }

    desc.actor = actor;
    desc.connectedActor = connectedActor;
    desc.frame = TransformToBody(world, entity, bodyEntity) * placement.frame;

    Physics::Constraint const* existing = current.id != Ids::InvalidId32 ? &Physics::JointContext::GetJoint(current) : nullptr;
    if (existing != nullptr && existing->desc.actor.id == actor.id && existing->desc.connectedActor.id == connectedActor.id &&
        existing->desc.frame.position == desc.frame.position && existing->desc.frame.rotation == desc.frame.rotation)
    {
        desc.connectedFrame = existing->desc.connectedFrame;
    }
    else
    {
        Math::transform actorPose;
        Physics::ActorContext::GetPositionOrientation(actor, actorPose.position, actorPose.rotation);
        Math::transform connectedPose;
        if (connectedActor.id != Ids::InvalidId32)
        {
            Physics::ActorContext::GetPositionOrientation(connectedActor, connectedPose.position, connectedPose.rotation);
        }

        // the joint frame in the space of the connected actor. Transform::GetRelative is not used, because it
        // divides by the scale with an approximate reciprocal, and a joint frame has to have a scale of exactly 1
        Math::transform const jointPose = actorPose * desc.frame;
        Math::quat const toConnected = Math::inverse(connectedPose.rotation);
        desc.connectedFrame = Math::transform(
            Math::rotate(toConnected, jointPose.position - connectedPose.position),
            toConnected * jointPose.rotation
        );
    }

    if (!placement.autoConnectedAnchor)
    {
        Math::transform const connectedToBody = connectedEntity != Game::Entity::Invalid()
            ? TransformToBody(world, joint.connectedBody, connectedEntity)
            : Math::transform();
        desc.connectedFrame.position = (connectedToBody * Math::transform(placement.connectedAnchor)).position;
    }

    if (current.id != Ids::InvalidId32)
    {
        Physics::JointContext::UpdateJoint(current, desc);
    }
    else
    {
        current = Physics::JointContext::CreateJoint(desc);
    }

    if (joint.jointId != current.id)
    {
        joint.jointId = current.id;
        world->SetComponent(entity, joint);
    }
    return false;
}

//------------------------------------------------------------------------------
/**
    A joint which broke is released, and the component which built it says so. The component keeps its
    values, so clearing the broken field and marking the joint changed builds it again.
*/
template <typename JOINT>
static void
BreakJointComponent(Game::World* world, Game::Entity entity, Physics::JointBreakEvent const& event)
{
    if (!world->HasComponent<JOINT>(entity))
    {
        return;
    }

    JOINT joint = world->GetComponent<JOINT>(entity);
    if (joint.jointId != event.joint.id)
    {
        return;
    }

    Physics::JointContext::DestroyJoint(event.joint);
    joint.jointId = Ids::InvalidId32;
    joint.broken = true;
    world->SetComponent(entity, joint);

    PhysicsFeature::JointBreakEventMessage::Send(entity, Game::GetComponentId<JOINT>(), event);
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::OnJointBreak(Util::Array<Physics::JointBreakEvent> const& events)
{
    Game::World* world = Game::GetWorld(WORLD_DEFAULT);
    for (Physics::JointBreakEvent const& event : events)
    {
        Game::Entity const entity = Game::Entity::FromId((Ids::Id64)event.userData);
        if (!Physics::JointContext::IsValid(event.joint) || !world->IsValid(entity))
        {
            continue;
        }

        // only the component which built the joint names it
        BreakJointComponent<PhysicsFeature::FixedJoint>(world, entity, event);
        BreakJointComponent<PhysicsFeature::DistanceJoint>(world, entity, event);
        BreakJointComponent<PhysicsFeature::HingeJoint>(world, entity, event);
        BreakJointComponent<PhysicsFeature::D6Joint>(world, entity, event);
    }
}

//------------------------------------------------------------------------------
/**
    Creates, updates and releases physx actors and shapes for one entity, according to what is queued
    for it. Returns true if a shape build needs another pass.
*/
static bool
RebuildPhysicsEntity(Game::World* world, Game::Entity entity, PhysicsFeature::PhysicsActor& actor, uint32_t const pending)
{
    bool const isBody = world->HasComponent<PhysicsFeature::PhysicsResource>(entity)
        || world->HasComponent<PhysicsFeature::Rigidbody>(entity)
        || world->HasComponent<PhysicsFeature::StaticBody>(entity);

    bool retry = false;

    if (pending & (PendingBody | PendingShape | PendingStructural))
    {
        if (world->HasComponent<PhysicsFeature::PhysicsResource>(entity))
        {
            BuildActorFromPhysicsResource(world, entity, actor);
        }
        else if (world->HasComponent<PhysicsFeature::Rigidbody>(entity))
        {
            BuildRigidbody(world, entity, actor);
        }
        else if (world->HasComponent<PhysicsFeature::StaticBody>(entity))
        {
            BuildStaticBody(world, entity, actor);
        }
        else
        {
            // the entity has no body component anymore, so its actor is released, which also releases
            // every shape attached to it. The component is kept around as an empty handle, and adding a
            // body component back builds a new actor
            Physics::ActorId const current = GetValidateActorId(entity, actor);
            if (current.id != Ids::InvalidId32)
            {
                MarkOwnedShapes(world, current);
                MarkAttachedJoints(world, current);
                Physics::DestroyActorInstance(current);
                actor.actorId = Ids::InvalidId32;
                actor.body = Game::Entity::Invalid();
            }
        }
    }

    if ((pending & PendingPose) && isBody)
    {
        Physics::ActorId const ownActor = GetValidateActorId(entity, actor);
        if (ownActor.id != Ids::InvalidId32)
            PushActorPose(world, entity, ownActor);
    }

    if ((pending & PendingShape) != 0 || ((pending & PendingPose) != 0 && !isBody))
    {
        if (world->HasComponent<PhysicsFeature::BoxCollider>(entity))
            retry = BuildBoxCollider(world, entity, actor) || retry;
        if (world->HasComponent<PhysicsFeature::SphereCollider>(entity))
            retry = BuildSphereCollider(world, entity, actor) || retry;
        if (world->HasComponent<PhysicsFeature::CapsuleCollider>(entity))
            retry = BuildCapsuleCollider(world, entity, actor) || retry;
        if (world->HasComponent<PhysicsFeature::PlaneCollider>(entity))
            retry = BuildPlaneCollider(world, entity, actor) || retry;
        if (world->HasComponent<PhysicsFeature::MeshCollider>(entity))
            retry = BuildMeshCollider(world, entity, actor) || retry;
        if (world->HasComponent<PhysicsFeature::HeightFieldCollider>(entity))
            retry = BuildHeightFieldCollider(world, entity, actor) || retry;
    }

    // releasing shapes whose collider component is gone walks every shape of the actor, so it is only
    // done for entities which were marked as having gained or lost a collider
    if (pending & PendingStructural)
    {
        Physics::ActorId const ownActor = GetValidateActorId(entity, actor);
        if (ownActor.id != Ids::InvalidId32)
            GarbageCollectShapes(world, entity, ownActor);
    }

    if (world->HasComponent<PhysicsFeature::Character>(entity))
    {
        PhysicsFeature::Character const character = world->GetComponent<PhysicsFeature::Character>(entity);

        if (pending & PendingController)
        {
            BuildCharacter(world, entity, actor);
        }
        else if ((pending & PendingPose) != 0 && Physics::CharacterContext::IsValid(character.characterId))
        {
            Physics::CharacterContext::SetCharacterPosition(character.characterId, CharacterCenter(world, entity, character));
        }
    }

    return retry;
}

//------------------------------------------------------------------------------
/**
    The step runs simulate() and fetchResults() back to back, so outside of it actors can be created and
    moved at any time, which is what makes building early safe.
*/
void
PhysicsManager::FlushQueued()
{
    if (PhysicsManager::HasInstance())
        PhysicsManager::Instance()->RebuildQueued();
}

//------------------------------------------------------------------------------
/**
    Rebuilds everything which has been queued since the last frame, and nothing else.
*/
void
PhysicsManager::RebuildQueued()
{
    if (this->rebuildQueue.IsEmpty())
        return;

    Game::World* world = Game::GetWorld(WORLD_DEFAULT);

    // the queue is walked as a copy, because rebuilding an entity queues other entities: the owners of
    // the shapes of an actor which is released, and the entity itself while the actor of the body its
    // shape hangs off is not built yet
    Util::Array<Game::Entity> queue;
    queue = this->rebuildQueue;
    this->rebuildQueue.Clear();

    for (Game::Entity const entity : queue)
    {
        if (!world->IsValid(entity) || !world->HasComponent<PhysicsFeature::PhysicsActor>(entity))
            continue;

        PhysicsFeature::PhysicsActor actor = world->GetComponent<PhysicsFeature::PhysicsActor>(entity);
        if (actor.pending == 0)
            continue;

        uint32_t const pending = actor.pending;

        // the mark is cleared before the entity is rebuilt, so that a mark added for the same entity
        // while its rebuild runs, which is what releasing an actor does to the owners of its shapes,
        // gets the entity back into the queue
        actor.pending = 0;
        world->SetComponent(entity, actor);

        bool const retry = RebuildPhysicsEntity(world, entity, actor, pending);

        // merge what the rebuild changed in the handle with what was marked while it ran, and keep the
        // entity queued as long as anything is left to do. A queued joint is left in the mark, because the
        // joints are built after this loop
        PhysicsFeature::PhysicsActor after = world->GetComponent<PhysicsFeature::PhysicsActor>(entity);
        actor.pending = after.pending | (retry ? PendingShape : PendingNone) | (pending & PendingJoint);
        if (actor.pending != 0 && after.pending == 0)
            this->rebuildQueue.Append(entity);

        world->SetComponent(entity, actor);
    }

    // The joints are built once every body of the pass has its actor, because a joint needs the actors on
    // both of its sides. Releasing an actor above released the joints attached to it and queued their owners,
    // so those are in the queue now as well. Building a joint releases no actor, so nothing is queued while
    // this runs
    for (IndexT i = 0; i < this->rebuildQueue.Size(); i++)
    {
        Game::Entity const entity = this->rebuildQueue[i];
        if (!world->IsValid(entity) || !world->HasComponent<PhysicsFeature::PhysicsActor>(entity))
        {
            continue;
        }

        PhysicsFeature::PhysicsActor actor = world->GetComponent<PhysicsFeature::PhysicsActor>(entity);
        if ((actor.pending & PendingJoint) == 0)
        {
            continue;
        }

        bool waiting = false;
        if (world->HasComponent<PhysicsFeature::FixedJoint>(entity))
        {
            waiting = BuildJoint<PhysicsFeature::FixedJoint>(world, entity) || waiting;
        }
        if (world->HasComponent<PhysicsFeature::DistanceJoint>(entity))
        {
            waiting = BuildJoint<PhysicsFeature::DistanceJoint>(world, entity) || waiting;
        }
        if (world->HasComponent<PhysicsFeature::HingeJoint>(entity))
        {
            waiting = BuildJoint<PhysicsFeature::HingeJoint>(world, entity) || waiting;
        }
        if (world->HasComponent<PhysicsFeature::D6Joint>(entity))
        {
            waiting = BuildJoint<PhysicsFeature::D6Joint>(world, entity) || waiting;
        }

        if (!waiting)
        {
            actor.pending &= ~PendingJoint;
            world->SetComponent(entity, actor);
        }
    }
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::InitPhysicsActor(Game::World*, Game::Entity entity, PhysicsFeature::PhysicsActor* actor)
{
    // a handle also starts living when an entity is copied rather than built, which is what happens
    // when the editor world is transferred to the game world. The actor and the body it points at
    // belong to the world it came from, so a handle which starts out here owns nothing, and it is
    // queued for a build from the components it arrives with
    actor->actorId = Ids::InvalidId32;
    actor->body = Game::Entity::Invalid();
    actor->shapeId = Ids::InvalidId32;
    actor->pending = PendingAll;

    n_assert(PhysicsManager::HasInstance());
    PhysicsManager::Instance()->rebuildQueue.Append(entity);
}

//------------------------------------------------------------------------------
/**
*/
static void
EnsureHandle(Game::World* world, Game::Entity entity)
{
    if (!world->HasComponent<PhysicsFeature::PhysicsActor>(entity))
        world->AddComponent<PhysicsFeature::PhysicsActor>(entity);
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::InitPhysicsResource(Game::World* world, Game::Entity entity, PhysicsFeature::PhysicsResource*)
{
    EnsureHandle(world, entity);
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::InitRigidbody(Game::World* world, Game::Entity entity, PhysicsFeature::Rigidbody*)
{
    EnsureHandle(world, entity);
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::InitStaticBody(Game::World* world, Game::Entity entity, PhysicsFeature::StaticBody*)
{
    EnsureHandle(world, entity);
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::InitBoxCollider(Game::World* world, Game::Entity entity, PhysicsFeature::BoxCollider*)
{
    n_assert(!HasOtherCollider(world, entity, Game::GetComponentId<PhysicsFeature::BoxCollider>()));
    EnsureHandle(world, entity);
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::InitSphereCollider(Game::World* world, Game::Entity entity, PhysicsFeature::SphereCollider*)
{
    n_assert(!HasOtherCollider(world, entity, Game::GetComponentId<PhysicsFeature::SphereCollider>()));
    EnsureHandle(world, entity);
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::InitCapsuleCollider(Game::World* world, Game::Entity entity, PhysicsFeature::CapsuleCollider*)
{
    n_assert(!HasOtherCollider(world, entity, Game::GetComponentId<PhysicsFeature::CapsuleCollider>()));
    EnsureHandle(world, entity);
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::InitPlaneCollider(Game::World* world, Game::Entity entity, PhysicsFeature::PlaneCollider*)
{
    n_assert(!HasOtherCollider(world, entity, Game::GetComponentId<PhysicsFeature::PlaneCollider>()));
    EnsureHandle(world, entity);
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::InitMeshCollider(Game::World* world, Game::Entity entity, PhysicsFeature::MeshCollider*)
{
    n_assert(!HasOtherCollider(world, entity, Game::GetComponentId<PhysicsFeature::MeshCollider>()));
    EnsureHandle(world, entity);
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::InitHeightFieldCollider(Game::World* world, Game::Entity entity, PhysicsFeature::HeightFieldCollider*)
{
    n_assert(!HasOtherCollider(world, entity, Game::GetComponentId<PhysicsFeature::HeightFieldCollider>()));
    EnsureHandle(world, entity);
}

//------------------------------------------------------------------------------
/**
    @note The order the components arrive in does not matter. A marker which arrives before the collider
    names nothing, and the shape is built as a trigger when the collider arrives.
*/
void
PhysicsManager::InitTriggerVolume(Game::World* world, Game::Entity entity, PhysicsFeature::TriggerVolume*)
{
    if (!HasCollider(world, entity))
    {
        n_warning("PhysicsManager: trigger volume on an entity without a collider. The marker names "
                  "nothing until a collider is added\n");
        return;
    }

    EnsureHandle(world, entity);
    PhysicsManager::MarkShapeChanged(world, entity);
}

//------------------------------------------------------------------------------
/**
    A trigger marker which goes away makes the shape a simulation shape again. The collider component is
    still there, so the shape is not released, only rebuilt without the trigger flag.
*/
void
PhysicsManager::OnTriggerVolumeDecay(Game::World* world, Game::Entity entity, PhysicsFeature::TriggerVolume*)
{
    PhysicsManager::MarkShapeChanged(world, entity);
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::InitCharacter(Game::World* world, Game::Entity entity, PhysicsFeature::Character* character)
{
    character->characterId = Physics::CharacterId(Ids::InvalidId32);

    EnsureHandle(world, entity);
    PhysicsManager::MarkCharacterChanged(world, entity);
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::OnCharacterDecay(Game::World*, Game::Entity, PhysicsFeature::Character* character)
{
    if (Physics::CharacterContext::IsValid(character->characterId))
        Physics::CharacterContext::DestroyCharacter(character->characterId);
}

//------------------------------------------------------------------------------
/**
    An entity whose handle goes away takes its physx actor with it. A handle which owned no actor was a
    collider belonging to another entity, and that entity is marked so that the shapes it no longer has
    a component for are released.
*/
void
PhysicsManager::OnDecay()
{
    Game::World* world = Game::GetWorld(WORLD_DEFAULT);

    Game::ComponentDecayBuffer const decayBuffer = world->GetDecayBuffer(Game::GetComponentId<PhysicsFeature::PhysicsActor>());

    // the decay buffer holds a copy of the whole component of every instance which decayed
    PhysicsFeature::PhysicsActor const* handles = (PhysicsFeature::PhysicsActor const*)decayBuffer.buffer;
    for (int i = 0; i < decayBuffer.size; i++)
    {
        PhysicsFeature::PhysicsActor const& handle = handles[i];

        Physics::ActorId const actorId(handle.actorId);
        if (Physics::ActorContext::IsValid(actorId))
        {
            MarkAttachedJoints(world, actorId);
            Physics::DestroyActorInstance(actorId);
        }

        if (handle.body != Game::Entity::Invalid())
            PhysicsManager::Mark(world, handle.body, PendingStructural);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
PollPhysicsResourceTransforms(
    Game::World* world, Game::Entity entity, Game::Position& position, Game::Orientation& orientation, PhysicsFeature::PhysicsResource const&, PhysicsFeature::PhysicsActor const& handle)
{
    Physics::ActorId const actorId = GetValidateActorId(entity, handle);
    if (actorId.id != Ids::InvalidId32)
    {
        Physics::ActorContext::GetPositionOrientation(actorId, position, orientation);

        Game::TransformHierarchy* hierarchy = world->GetHierarchy();
        if (hierarchy->IsInHierarchy(entity))
        {
            hierarchy->SetWorldTransform(entity);
        }
    }
}

//------------------------------------------------------------------------------
/**
*/
void
PassKinematicTransforms(
    Game::World* world, Game::Entity entity, Game::Position const& position, Game::Orientation const& orientation, PhysicsFeature::PhysicsResource const&,
    PhysicsFeature::IsKinematic, PhysicsFeature::PhysicsActor const& handle)
{
    Physics::ActorId const actorId = GetValidateActorId(entity, handle);
    if (actorId.id != Ids::InvalidId32)
    {
        Physics::ActorContext::SetPositionOrientation(actorId, position, orientation);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
PollRigidbodyTransform(
    Game::World* world, Game::Entity entity, PhysicsFeature::Rigidbody const& body, Game::Position& position, Game::Orientation& orientation,
    PhysicsFeature::PhysicsActor const& handle)
{
    if (body.actorType == PhysicsFeature::ActorType::Kinematic)
        return;

    if (world->HasComponent<Game::Static>(entity))
        return;

    Physics::ActorId const actorId = GetValidateActorId(entity, handle);
    if (actorId.id == Ids::InvalidId32)
        return;

    Physics::ActorContext::GetPositionOrientation(actorId, position, orientation);

    Game::TransformHierarchy* hierarchy = world->GetHierarchy();
    if (hierarchy->IsInHierarchy(entity))
    {
        hierarchy->SetWorldTransform(entity);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
WriteKinematicRigidbody(
    Game::World* world, Game::Entity entity, PhysicsFeature::Rigidbody const& body, Game::Position const& position,
    Game::Orientation const& orientation, PhysicsFeature::PhysicsActor const& handle)
{
    if (body.actorType != PhysicsFeature::ActorType::Kinematic)
        return;

    Physics::ActorId const actorId = GetValidateActorId(entity, handle);
    if (actorId.id == Ids::InvalidId32)
        return;

    Physics::ActorContext::SetPositionOrientation(actorId, position, orientation);
}

//------------------------------------------------------------------------------
/**
    PhysX clears the forces of a body after each step, so the force is added again inside the physics frame,
    which runs once for every step
*/
void
ApplyConstantForce(
    Game::World* world, Game::Entity entity, PhysicsFeature::ConstantForce const& constantForce, PhysicsFeature::PhysicsActor const& handle)
{
    Physics::ActorId const actorId = GetValidateActorId(entity, handle);
    if (actorId.id == Ids::InvalidId32)
    {
        return;
    }

    Math::vec3 const zero(0.0f);
    Math::vec3 force = constantForce.force;
    Math::vec3 torque = constantForce.torque;
    if (constantForce.relativeForce != zero || constantForce.relativeTorque != zero)
    {
        Math::vec3 position;
        Math::quat orientation;
        Physics::ActorContext::GetPositionOrientation(actorId, position, orientation);
        force += Math::rotate(orientation, constantForce.relativeForce);
        torque += Math::rotate(orientation, constantForce.relativeTorque);
    }

    // a force wakes the body, so a body with nothing to add is left to fall asleep
    if (force == zero && torque == zero)
    {
        return;
    }

    Physics::ActorContext::ApplyForce(actorId, force, torque);
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::InitPhysicsFrameEvent()
{
    Game::World* world = Game::GetWorld(WORLD_DEFAULT);
    Game::FrameEvent* event = world->GetFramePipeline().GetFrameEvent("OnPhysicsFrame");

    // PhysX only allows reads and writes to the actors before simulate() and after fetchResults(), so the order
    // inside the physics frame is: drain the queue, write the kinematic poses, add the constant forces, step, poll
    // the dynamic poses
    event->AddCallback(100, Game::BothPhases, [this](Game::World* world) { this->RebuildQueued(); });

    Game::ProcessorBuilder(world, "PhysicsManager.PassKinematicTransforms"_atm)
        .Excluding<Game::Static>()
        .On("OnPhysicsFrame")
        .Order(110)
        .Func(&PassKinematicTransforms)
        .Build();

    Game::ProcessorBuilder(world, "PhysicsManager.WriteKinematicRigidbody"_atm)
        .On("OnPhysicsFrame")
        .Order(115)
        .Func(&WriteKinematicRigidbody)
        .Build();

    // A sleeping body is tagged Game::Static, and it is still visited, because the force a script sets is what
    // wakes it again
    Game::ProcessorBuilder(world, "PhysicsManager.ApplyConstantForce"_atm)
        .Excluding<PhysicsFeature::Character>()
        .On("OnPhysicsFrame")
        .Order(120)
        .Func(&ApplyConstantForce)
        .Build();

    Game::ProcessorBuilder(world, "PhysicsManager.PollPhysicsResourceTransforms"_atm)
        .Excluding<Game::Static, PhysicsFeature::IsKinematic>()
        .On("OnPhysicsFrame")
        .Order(200)
        .Func(&PollPhysicsResourceTransforms)
        .Build();

    Game::ProcessorBuilder(world, "PhysicsManager.PollRigidbodyTransform"_atm)
        .Excluding<Game::Static, PhysicsFeature::Character>()
        .On("OnPhysicsFrame")
        .Order(210)
        .Func(&PollRigidbodyTransform)
        .Build();
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::OnActivate()
{
    Game::Manager::OnActivate();

    this->InitPhysicsFrameEvent();
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::OnDeactivate()
{
    Game::Manager::OnDeactivate();
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsManager::OnCleanup(Game::World* world)
{
    n_assert(PhysicsManager::HasInstance());

    Game::FilterBuilder::FilterCreateInfo filterInfo;
    filterInfo.inclusive[0] = Game::GetComponentId<PhysicsFeature::PhysicsActor>();
    filterInfo.access[0] = Game::AccessMode::READ;
    filterInfo.numInclusive = 1;

    Game::Filter filter = Game::FilterBuilder::CreateFilter(filterInfo);
    Game::Dataset data = world->Query(filter);
    for (int v = 0; v < data.numViews; v++)
    {
        Game::Dataset::View const& view = data.views[v];
        PhysicsFeature::PhysicsActor const* handles = (PhysicsFeature::PhysicsActor const*)view.buffers[0];

        for (IndexT i = 0; i < view.numInstances; ++i)
        {
            Physics::ActorId const actorId(handles[i].actorId);
            if (Physics::ActorContext::IsValid(actorId))
                Physics::DestroyActorInstance(actorId);
        }
    }

    Game::DestroyFilter(filter);

    this->rebuildQueue.Clear();
}

} // namespace PhysicsFeature
