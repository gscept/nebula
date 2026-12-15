#pragma once
//------------------------------------------------------------------------------
/**
    @class  PhysicsFeature::PhysicsManager

    @copyright
    (C) 2020 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "core/refcounted.h"
#include "core/singleton.h"
#include "game/manager.h"
#include "game/category.h"
#include "game/component.h"
#include "game/entity.h"
#include "game/world.h"
#include "basegamefeature/components/basegamefeature.h"
#include "memdb/tablesignature.h"
#include "physicsinterface.h"
#include "physics/actorcontext.h"
#include "physics/jointcontext.h"
#include "resources/resourceserver.h"
#include "components/physicsfeature.h"
#include "game/api.h"

namespace PhysicsFeature
{

/// what the physics manager has queued for an entity, mixed together in the pending field of the
/// PhysicsActor component. Adding and removing components is picked up by the component inits and
/// decay callbacks, everything else is pinged by whoever changed the entity
enum PhysicsPending : uint32_t
{
    PendingNone = 0,            ///< nothing queued for the entity
    PendingPose = 1 << 0,       ///< push the pose of the actor, and the local pose of its shapes
    PendingShape = 1 << 1,      ///< build or update the shapes of the collider components
    PendingBody = 1 << 2,       ///< create or update the physx actor of the body component
    PendingStructural = 1 << 3, ///< the actor has to look through its shapes for owners which no longer have a component. Only needed when the handle of an entity cannot name the shape it built, because a handle which can name its shape releases that shape itself
    PendingController = 1 << 4, ///< build or rebuild the character controller of the entity. A controller reads its shape parameters when it is created, so a change to them means making a new one
    PendingJoint = 1 << 5,      ///< build or update the joints of the joint components. Joints are built after every body of the pass, because a joint needs the actors on both of its sides
    PendingAll = PendingPose | PendingShape | PendingBody | PendingStructural | PendingController | PendingJoint,
};

class PhysicsManager : public Game::Manager
{
    __DeclareClass(PhysicsManager)
    __DeclareSingleton(PhysicsManager)
public:
    PhysicsManager();
    virtual ~PhysicsManager();

    void OnActivate() override;
    void OnDeactivate() override;
    void OnDecay() override;
    void OnCleanup(Game::World* world) override;

    // initializes the PhysicsActor component, which is the handle that owns the physx actor of an entity and the shape if any
    static void InitPhysicsActor(Game::World*, Game::Entity, PhysicsFeature::PhysicsActor*);

    
    static void InitPhysicsResource(Game::World*, Game::Entity, PhysicsFeature::PhysicsResource*);
    static void InitRigidbody(Game::World*, Game::Entity, PhysicsFeature::Rigidbody*);
    static void InitStaticBody(Game::World*, Game::Entity, PhysicsFeature::StaticBody*);
    static void InitBoxCollider(Game::World*, Game::Entity, PhysicsFeature::BoxCollider*);
    static void InitSphereCollider(Game::World*, Game::Entity, PhysicsFeature::SphereCollider*);
    static void InitCapsuleCollider(Game::World*, Game::Entity, PhysicsFeature::CapsuleCollider*);
    static void InitPlaneCollider(Game::World*, Game::Entity, PhysicsFeature::PlaneCollider*);
    static void InitMeshCollider(Game::World*, Game::Entity, PhysicsFeature::MeshCollider*);
    static void InitHeightFieldCollider(Game::World*, Game::Entity, PhysicsFeature::HeightFieldCollider*);

    /// Marks a collider the entity already has as a trigger. A volume does not carry a shape of its own,
    /// so this only says what the shape the collider component built is. PhysX cannot make a triangle mesh
    /// or a height field a trigger, so a marker on one of those answers with an error
    static void InitTriggerVolume(Game::World*, Game::Entity, PhysicsFeature::TriggerVolume*);

    /// decay callback of the trigger marker, which makes the shape stop being a trigger
    static void OnTriggerVolumeDecay(Game::World*, Game::Entity, PhysicsFeature::TriggerVolume*);

    /// Initialize character component. The controller is built from the component, and the entity's Position is
    /// the foot of the character rather than the center of its shape
    static void InitCharacter(Game::World*, Game::Entity, PhysicsFeature::Character*);

    /// decay callback of the character component
    static void OnCharacterDecay(Game::World*, Game::Entity, PhysicsFeature::Character*);

    /// init callback of the joint components. A joint is built on the body of the entity, so an entity
    /// without a body has a joint component which does nothing until it gets one
    template <typename JOINT>
    static void InitJointComponent(Game::World*, Game::Entity, JOINT*);

    /// decay callback of the joint components, which releases the joint the component built
    template <typename JOINT>
    static void OnJointComponentDecay(Game::World*, Game::Entity, JOINT*);

    /// releases a joint which was built for the entity. An id which does not name a joint of the entity is
    /// ignored, which is the case for a component copied from another world
    static void ReleaseJoint(Game::Entity, uint32_t jointId);

    /// the joint components of the entity changed. A joint which broke is only built again once the
    /// broken field is cleared, and this has to be called after clearing it
    static void MarkJointChanged(Game::World*, Game::Entity);

    /// the joint break callback of the physics scene. The joint is released, the broken field of its
    /// component set, and a JointBreakEventMessage sent for the entity
    static void OnJointBreak(Util::Array<Physics::JointBreakEvent> const& events);

    /// queues up work for an entity, see PhysicsPending. An entity which is already queued keeps what is
    /// already queued, its component values are read when the queue is drained
    static void Mark(Game::World*, Game::Entity, uint32_t pending);

    /// the collider components of the entity were changed, or added to an entity which already had a
    /// handle. Removing one is picked up on its own, by the decay callback. Also call this after an
    /// entity with a collider has been moved to another parent, which detaches its shape from the
    /// actor it used to hang off and attaches it to the new one.
    static void MarkShapeChanged(Game::World*, Game::Entity);

    /// the body component of the entity changed: actor type, mass, damping, gravity, ccd, collision
    /// group or collision feedback. Adding or removing one is picked up on its own, by the init and
    /// the decay callback
    static void MarkBodyChanged(Game::World*, Game::Entity);

    /// Marks that the character component changed. A controller reads its shape parameters when it is created, so
    /// a change to radius, height, extents or the shape type means making a new controller
    static void MarkCharacterChanged(Game::World*, Game::Entity);

    /// the entity moved. The poll processors push and pull the pose of kinematic and dynamic bodies
    /// every frame, so this is only needed to move a static body, or a collider relative to its body
    static void MarkPoseChanged(Game::World*, Game::Entity);

    /// the value of a component was written on an entity which already has a handle. mapping
    /// from a component to the mark its change means. Lets a tool that writes component
    /// values ping without knowing which physics components are bodies and which are colliders
    static void MarkComponentChange(Game::World*, Game::Entity, Game::ComponentId);

    /// the collider components as a signature. An entity is only allowed one of them, so this can
    /// be used e.g. to check if an entity already has any collider component.
    static MemDb::TableSignature const& ColliderSignature();

    /// true when the entity has any of the collider components
    static bool HasCollider(Game::World*, Game::Entity);

    /// true when the component is one of the collider components
    static bool IsColliderComponent(Game::ComponentId);

    static Physics::ShapeId GetShapeForEntity(Game::World*, Game::Entity);

    static void ReleaseShapeForEntity(Game::World*, Game::Entity);

    /// builds what is queued now instead of at the next physics frame. The queue is otherwise drained inside
    /// the physics frame, which runs after OnFrame and only when a fixed step is due, so a query made from
    /// OnFrame would not see the colliders of a level that was just loaded or of entities created since
    static void FlushQueued();

    /// decay callback of the collider components, see MarkShapeChanged
    template <typename COMPONENT_TYPE>
    static void OnColliderComponentDecay(Game::World*, Game::Entity, COMPONENT_TYPE*);

    /// decay callback of the body components, which releases the physx actor of the entity
    template <typename COMPONENT_TYPE>
    static void OnBodyComponentDecay(Game::World*, Game::Entity, COMPONENT_TYPE*);

private:
    /// builds the processors and callbacks of the physics frame event. The order inside the event is what keeps
    /// the actor writes before the step and the polls after it
    void InitPhysicsFrameEvent();

    // rebuilds everything which was queued since the last frame. An entity stays queued while the
    // actor of the body its shape hangs off is not built yet. Geometry which cannot be loaded is a
    // warned failure, nothing polls for the resource, whoever streams it pings when it is ready.
    // Joints are built last, once every body of the pass has its actor
    void RebuildQueued();

    Util::Array<Game::Entity> rebuildQueue;
};

//------------------------------------------------------------------------------
/**
    A collider component which goes away releases the shape its entity built.
*/
template <typename COMPONENT_TYPE>
inline void
PhysicsManager::OnColliderComponentDecay(Game::World* world, Game::Entity entity, COMPONENT_TYPE*)
{
    PhysicsManager::ReleaseShapeForEntity(world, entity);
}

//------------------------------------------------------------------------------
/**
    A body component which goes away means that the entity is no longer a body, so its actor, and
    with it every shape attached to it, is released.
*/
template <typename COMPONENT_TYPE>
inline void
PhysicsManager::OnBodyComponentDecay(Game::World* world, Game::Entity entity, COMPONENT_TYPE*)
{
    PhysicsManager::Mark(world, entity, PendingBody | PendingStructural);
}

//------------------------------------------------------------------------------
/**
    A component also starts living when an entity is copied from another world, which is what the editor
    does when it starts the game. The joint the id names belongs to that world, so a component which
    starts out here names nothing.
*/
template <typename JOINT>
inline void
PhysicsManager::InitJointComponent(Game::World* world, Game::Entity entity, JOINT* joint)
{
    joint->jointId = Ids::InvalidId32;
    joint->broken = false;
    PhysicsManager::MarkJointChanged(world, entity);
}

//------------------------------------------------------------------------------
/**
*/
template <typename JOINT>
inline void
PhysicsManager::OnJointComponentDecay(Game::World*, Game::Entity entity, JOINT* joint)
{
    PhysicsManager::ReleaseJoint(entity, joint->jointId);
}

} // namespace PhysicsFeature
