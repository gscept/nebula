#pragma once
//------------------------------------------------------------------------------
/**
    @class Physics::PhysicsInterface
    

    @copyright
    (C) 2019-2020 Individual contributors, see AUTHORS file
*/
#include "ids/id.h"
#include "ids/idallocator.h"
#include "timing/time.h"
#include "util/bitfield.h"
#include "util/color.h"
#include "util/delegate.h"
#include "util/set.h"
#include "util/arraystack.h"
#include "util/stringatom.h"
#include "math/mat4.h"
#include "math/transform.h"
#include "resources/resourceid.h"
#include "flat/physics/material.h"

#include <functional>
#include "PxPhysicsAPI.h"

//------------------------------------------------------------------------------

namespace Physics
{

RESOURCE_ID_TYPE(ActorResourceId);
RESOURCE_ID_TYPE(AggregateResourceId);
RESOURCE_ID_TYPE(PhysicsResourceId);
RESOURCE_ID_TYPE(ConstraintResourceId);

enum ActorType
{
    Static,
    Kinematic,
    Dynamic,
};

enum CharacterCollisionBits
{
    Sides	= 0, // Character is colliding to the sides.
    Up		= 1, // Character has collision above.
    Down    = 2, // Character has collision below.
    CharacterCollisionBitsMax
};

using CharacterCollision = Util::BitField<CharacterCollisionBitsMax>;

enum AxisLockBits
{
    LockLinearX  = 0, // Movement along the world X axis is locked.
    LockLinearY  = 1, // Movement along the world Y axis is locked.
    LockLinearZ  = 2, // Movement along the world Z axis is locked.
    LockAngularX = 3, // Rotation around the world X axis is locked.
    LockAngularY = 4, // Rotation around the world Y axis is locked.
    LockAngularZ = 5, // Rotation around the world Z axis is locked.
    AxisLockBitsMax
};

using AxisLock = Util::BitField<16>;

struct Material
{
    physx::PxMaterial * material;
    Util::StringAtom name;
    uint64_t serialId;
    float density;
};

struct ActorId
{
    Ids::Id32 id;
    ActorId() : id(Ids::InvalidId32) {}
    ActorId(uint32_t i) : id(i) {}
};

struct CharacterId
{
    Ids::Id32 id;
    CharacterId() : id(Ids::InvalidId32) {}
    CharacterId(uint32_t i) : id(i) {}
};

struct ConstraintId
{
    Ids::Id32 id;
    ConstraintId() : id(Ids::InvalidId32) {}
    ConstraintId(uint32_t i) : id(i) {}
    const bool operator==(const ConstraintId& rhs) const { return id == rhs.id; }
};

struct AggregateId
{
    Ids::Id32 id;
    AggregateId() : id(Ids::InvalidId32) {}
    AggregateId(uint32_t i) : id(i) {}
};

struct ShapeId
{
    Ids::Id32 id;
    ShapeId() : id(Ids::InvalidId32) {}
    ShapeId(uint32_t i) : id(i) {}
    const bool operator==(const ShapeId& rhs) const { return id == rhs.id; }
};

struct Actor
{
    physx::PxActor* actor;
    ActorId id;
    ActorResourceId res;

    /// false when this context only holds a record for the actor and not the actor itself, which is
    /// the case for the actor a character controller owns
    bool ownsActor = true;

    Util::Array<ShapeId> shapes;

    /// the joints attached to the actor, on either side. PhysX takes a joint out of the scene when one of
    /// its actors is released, so the actor has to know which joints to release with it
    Util::Array<ConstraintId> joints;

    float mass;
    uint32_t collisionGroup;
    uint32_t feedback;
    AxisLock axisLock;
    uint64_t userData;
#ifdef NEBULA_DEBUG
    Util::String debugName;
#endif
};


struct Shape
{
    physx::PxShape* shape;
    ShapeId id;
    ActorId actor;
    IndexT materialId;
    bool isTrigger;
    uint32_t mask = 0xFFFFFFFF;
    bool reportExit = true;
    /// hash of the description the current geometry was built from, used to detect changes
    uint64_t geometryHash;
    uint64_t userData;
#ifdef NEBULA_DEBUG
    Util::String debugName;
#endif
};

//------------------------------------------------------------------------------
/**
    A shape a character controller hit during its move.

    @note Only a shape hit is reported. A controller cannot name the other controller it hit as an
    entity, so controller against controller hits are not turned into an event.
*/
struct CharacterHitEvent
{
    CharacterId character;
    ActorId actor;
    ShapeId shape;

    Math::point position;
    Math::vector normal;
    float distance;
};

using CharacterHitCallbackType = void (*) (const CharacterHitEvent&);

struct Character
{
    physx::PxController* controller;
    Physics::ColliderType type;
    CharacterId id;

    /// The controller owns a physx actor internally. This context holds a record for that actor and
    /// for the shape attached to it, which is what lets a scene query name the entity the controller
    /// belongs to, and what lets the contact callbacks resolve it
    ActorId actor;
    ShapeId shape;

    uint32_t collisionGroup;
    uint32_t collisionMask;

    /// the report the create info carried, kept so the hit report can be forwarded without a lookup
    CharacterHitCallbackType reportCallback;

    uint64_t userData;
#ifdef NEBULA_DEBUG
    Util::String debugName;
#endif
};

//------------------------------------------------------------------------------
/**
    The kinds of joint. A distance joint is a PhysX distance joint, every other kind is a D6 joint with
    the degrees of freedom of that kind, which is what gives a hinge a spring towards a target angle.
*/
enum JointType
{
    JointType_Fixed = 0,    ///< no relative motion
    JointType_Distance = 1, ///< keeps the two anchors within a distance range, optionally with a spring
    JointType_Hinge = 2,    ///< rotates around the X axis of the joint frame
    JointType_D6 = 3,       ///< every degree of freedom is locked, limited or free on its own
};

//------------------------------------------------------------------------------
/**
    What a degree of freedom of a D6 joint allows.
*/
enum JointMotion
{
    JointMotion_Locked = 0,  ///< no motion
    JointMotion_Limited = 1, ///< motion within the limit
    JointMotion_Free = 2,    ///< the full range of motion
};

//------------------------------------------------------------------------------
/**
    A joint description / create info.

    The joint belongs to the actor and is connected to the connected actor, which follows how PhysX names
    the two sides: the connected actor is actor0, the parent the joint frame is measured from, and the actor
    is actor1. An angle or a drive velocity is the motion of the actor relative to the connected actor.

    Angles are in radians. Only the parameters of the joint type are read.
*/
struct JointDescription
{
    JointType type = JointType_Fixed;

    /// the body the joint belongs to
    ActorId actor;
    /// the body it is connected to. An invalid id attaches the joint to the world
    ActorId connectedActor;

    /// the joint frame relative to the actor
    Math::transform frame;
    /// the joint frame relative to the connected actor, in world space when the joint is attached to the world
    Math::transform connectedFrame;

    /// the force and the torque that break the joint. 0 means the joint does not break
    float breakForce = 0.0f;
    float breakTorque = 0.0f;

    /// whether the two bodies collide with each other
    bool collideConnected = false;

    struct DistanceParams
    {
        /// the anchors are kept at least this far apart. 0 leaves the lower end open
        float minDistance = 0.0f;
        /// and at most this far apart
        float maxDistance = 0.0f;
        /// the spring which pulls the anchors back into the range. 0 makes the range a hard limit
        float stiffness = 10.0f;
        float damping = 0.2f;
        /// how far the distance may leave the range before the joint acts
        float tolerance = 0.025f;
    } distance;

    struct HingeParams
    {
        /// the rotation is kept between the lower and the upper limit
        bool limitEnabled = false;
        float lowerLimit = 0.0f;
        float upperLimit = 0.0f;
        /// how much of the velocity is kept when the limit is hit, between 0 and 1
        float limitBounce = 0.0f;

        /// spring towards the target angle. Damping on its own slows the rotation down
        float stiffness = 0.0f;
        float damping = 0.0f;
        float targetAngle = 0.0f;

        /// a motor drives the rotation at a velocity in radians per second, with at most the force. The motor
        /// takes the place of the spring's damping, so a spring and a motor together drive towards the target
        /// angle at most at the motor's force
        bool motorEnabled = false;
        float motorVelocity = 0.0f;
        float motorForce = 0.0f;
    } hinge;

    struct D6Params
    {
        /// what each degree of freedom allows: along X, Y and Z, around X (twist), Y and Z (swing)
        JointMotion linearX = JointMotion_Locked;
        JointMotion linearY = JointMotion_Locked;
        JointMotion linearZ = JointMotion_Locked;
        JointMotion angularX = JointMotion_Locked;
        JointMotion angularY = JointMotion_Locked;
        JointMotion angularZ = JointMotion_Locked;

        /// how far the limited linear axes may move together, which is a line, a disc or a sphere depending on
        /// how many of them are limited
        float linearLimit = 0.0f;
        /// a spring makes the linear limit soft. 0 makes it hard
        float linearLimitStiffness = 0.0f;
        float linearLimitDamping = 0.0f;

        /// the range of the twist, around X
        float twistLowerLimit = 0.0f;
        float twistUpperLimit = 0.0f;
        /// the half angles of the swing cone, around Y and around Z
        float swingYLimit = 0.0f;
        float swingZLimit = 0.0f;
    } d6;

    uint64_t userData = 0;
};

//------------------------------------------------------------------------------
/**
    A joint this context holds. The description is kept as it was last applied, which is how the joint's
    current frames and actors are read back without asking PhysX.
*/
struct Constraint
{
    ConstraintId id;
    Ids::Id32 res;
    physx::PxJoint* joint;
    JointDescription desc;
};

struct Aggregate
{
    AggregateId id;
    AggregateResourceId res;
    Util::Array<ActorId> actors;
    Util::Array<ConstraintId> constraints;
};

using UpdateFunctionType = void (*) (const Actor&);

struct ContactEvent
{
    ActorId actor0;
    ActorId actor1;

    Math::point position;
    Math::vector normal;
    Math::vector impulse;
    float separation;
};

using EventCallbackType = void (*) (const Util::Array<ContactEvent>&);

enum TriggerStatus
{
    TriggerStatus_Invalid = 0,  ///< not a trigger report
    TriggerStatus_Enter = 1,    ///< the two shapes started overlapping on this step
    TriggerStatus_Exit = 2,     ///< they stopped overlapping on this step
};

//------------------------------------------------------------------------------
/**
    An overlap a trigger shape reported.

    @note The field order is the layout the C# mirror is generated from, so both sides have to be synced.
    The order puts the eight byte ids first and the four byte ones after them, which is what keeps the
    padding the same on both sides.
*/
struct TriggerEvent
{
    uint64_t entity;      // the entity the trigger shape belongs to, which is the volume
    uint64_t otherEntity; // the entity the other shape belongs to
    uint32_t shapeId;
    uint32_t otherShapeId;
    TriggerStatus status;
};

using TriggerEventCallbackType = void (*) (const Util::Array<TriggerEvent>&);

//------------------------------------------------------------------------------
/**
    A joint which broke on a step, because the force or the torque on it went over what it was given.
    PhysX keeps a broken joint, but it no longer constrains anything.
*/
struct JointBreakEvent
{
    ConstraintId joint;
    /// the user data of the joint's description
    uint64_t userData;
};

using JointBreakCallbackType = void (*) (const Util::Array<JointBreakEvent>&);

struct CharacterCreateInfo
{
    struct CapsuleInfo
    {
        /// Radius of this capsule.
        float radius;
        /// Height of this capsule. The total height will be `height + 2 * radius`.
        float height; 
        /// If set to `false`, the capsule will climb over surfaces according to
        /// impact normal. If set to `true`, climbing will be limited according to
        /// the step offset.
        bool constrainClimbing;
    };
    struct BoxInfo
    {
        /// Half the width, height and depth of the characters AABB collider.
        Math::float3 halfExtents;
    };
    
    /// Determines the type of collider that the character will use.
    /// If set to Box, you need to fill out the CharacterCreateInfo::box information.
    /// If set to Capsule, you need to fill out the CharacterCreateInfo::capsule information.
    Physics::ColliderType type = Physics::ColliderType_Capsule;

    /// The maximum slope which the character can walk up. Defined as cosine of desired limit angle.
    float slopeLimit = 0.707f;
    
    /// Should the character slide down slopes?
    bool slideOnSlopes = false;
    
    /// The contact offset used by the controller.
	/// Specifies a skin around the object within which contacts will be generated.
	/// Use it to avoid numerical precision issues.
    float contactOffset = 0.1f;

    /// The maximum height of an obstacle which the character can climb.
    float stepOffset = 0.5f;

    /// Optional physics material to use.
    /// @see Physics::SetPhysicsMaterial
    /// @see Physics::LookupMaterial
    IndexT materialId = InvalidIndex;

    /// word0 of the shape's filter data, which is what the simulation filter shader reads.
    /// A character with the default group 0 is accepted by every query and collides with everything.
    uint32_t collisionGroup = 0;

    /// The set of groups the controller accepts when it moves, matched against word0 of the hit
    /// shape's filter data. The controller's own group is never accepted, so a character does not
    /// collide with itself.
    uint32_t collisionMask = 0xFFFFFFFF;

    union {
        /// AABB information. Make sure to set type to Box if using this.
        BoxInfo box;
        /// Capsule information. Make sure to set type to Capsule if using this.
        CapsuleInfo capsule = {0.5f, 0.8, false};
    };

    /// Can be used to store application side information in the character.
    uint64_t userData = 0;

    /// Called for every shape the controller hits during move. The report is only generated when
    /// move is called, which is the physics frame.
    CharacterHitCallbackType reportCallback = nullptr;
};

//------------------------------------------------------------------------------
/**
    A collider description / create info. Mesh and heightfield colliders read their geometry
    through the registered Physics::GeometryLoader.

    @see    Physics::GeometryLoader
*/
struct ColliderDescription
{
    Physics::ColliderType type = Physics::ColliderType_Box;
    IndexT materialId = InvalidIndex;
    bool isTrigger = false;

    /// word2 of the shape's filter data, which is the set of groups a trigger shape accepts. Only a
    /// trigger pair reads it, and the default accepts everything
    uint32_t mask = 0xFFFFFFFF;

    /// word3 of the shape's filter data, bit 0. A trigger with this bit set reports the overlap ending as
    /// well as it starting. Only a trigger pair reads it
    bool reportExit = true;

    /// local transform of the shape, relative to the actor it belongs to
    Math::transform transform;

    Math::vec3 scale = Math::vec3(1.0f, 1.0f, 1.0f);

    /// shape parameters. Only the ones matching the collider type are read
    Math::vec3 boxExtents = Math::vec3(0.5f, 0.5f, 0.5f);   // half extents
    float sphereRadius = 0.5f;
    float capsuleRadius = 0.5f;
    float capsuleHalfHeight = 0.5f;

    /// mesh and heightfield geometry is read through the geometry loader, from a URN such as folder:file:msh
    Util::StringAtom resource;
    IndexT primGroup = 0;
    Physics::MeshTopology topology = Physics::MeshTopology_Triangles;
    float heightRange = 1.0f;
    float targetSizeX = 1.0f;
    float targetSizeY = 1.0f;

    uint64_t userData = 0;
};

//------------------------------------------------------------------------------
/**
    A physics body description.
*/
struct BodyDescription
{
    Physics::ActorType type = Physics::Dynamic;
    IndexT scene = 0;
    Math::transform transform;

    /// 0 means the mass is derived from the shape volumes and the material densities
    float mass = 0.0f;
    float linearDamping = 0.0f;
    float angularDamping = 0.0f;
    bool useGravity = true;
    bool ccd = false;

    uint32_t collisionGroup = 0;
    Physics::CollisionFeedback feedback = Physics::CollisionFeedback_Full;

    /// the world space axes the body is locked along or around.
    AxisLock axisLock;

    uint64_t userData = 0;
};

/// physx scene classes, foundation and physics are duplicated here for convenience
/// instead of static getters, might be removed later on
struct Scene
{    
    physx::PxFoundation *foundation = nullptr;
    physx::PxPhysics *physics = nullptr;
    physx::PxScene *scene = nullptr;
    physx::PxControllerManager *controllerManager = nullptr;
    physx::PxDefaultCpuDispatcher *dispatcher = nullptr;
    UpdateFunctionType updateFunction = nullptr;
    EventCallbackType eventCallback = nullptr;
    TriggerEventCallbackType triggerEventCallback = nullptr;
    JointBreakCallbackType jointBreakCallback = nullptr;
    Util::Array<Physics::ContactEvent> eventBuffer;
    Util::Array<Physics::TriggerEvent> triggerEventBuffer;
    Util::Array<Physics::JointBreakEvent> jointBreakBuffer;
    Util::Set<Ids::Id32> activeActors;
};

/// initialize the physics subsystem and create a default scene
void Setup();
/// close the physics subsystem
void ShutDown();

/// perform a sync simulation step on every scene
void Step(Timing::Time delta);
/// one sync simulation step of a single scene. Actor reads and writes have to happen outside of this
void Step(Timing::Time delta, IndexT scene);
/// send buffered OmniPVD data to opvd-viewer (-omnipvd), call once per frame, also when not stepping
void FlushOmniPvd();

///
IndexT CreateScene();
///
void DestroyScene(IndexT scene);

///
Physics::Scene& GetScene(IndexT idx = 0);

/// called once per step for every actor PhysX reported active on that step
void SetActiveActorCallback(UpdateFunctionType callback, IndexT sceneId = 0);
///
void SetEventCallback(EventCallbackType callback, IndexT sceneId = 0);
/// called once per step for every trigger pair PhysX reported on that step
void SetTriggerEventCallback(TriggerEventCallbackType callback, IndexT sceneId = 0);
/// called once per step with the joints that broke on that step
void SetJointBreakCallback(JointBreakCallbackType callback, IndexT sceneId = 0);


/// render a debug visualization of the level
void RenderDebug();

/// 
void SetOnSleepCallback(Util::Delegate<void(ActorId* id, SizeT num)> const& callback);
///
void SetOnWakeCallback(Util::Delegate<void(ActorId* id, SizeT num)> const& callback);

///
IndexT SetPhysicsMaterial(Util::StringAtom name, float staticFriction, float dynamicFriction, float restition, float density, Physics::CombineMode frictionCombineMode = CombineMode_Average, Physics::CombineMode restitutionCombineMode = CombineMode_Average, Physics::CombineMode dampingCombineMode = CombineMode_Average);
///
Material & GetMaterial(IndexT idx);
///
IndexT LookupMaterial(Util::StringAtom name);
/// 
SizeT GetNrMaterials();

///
ActorId CreateActorInstance(Physics::ActorResourceId id, Math::transform const& trans, Physics::ActorType type, uint64_t userData, IndexT scene = 0);
///
void DestroyActorInstance(Physics::ActorId id);

}
//------------------------------------------------------------------------------
