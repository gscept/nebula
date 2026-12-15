//------------------------------------------------------------------------------
//  @file jointcontext.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "PxConfig.h"
#include "extensions/PxD6Joint.h"
#include "extensions/PxDistanceJoint.h"
#include "physics/jointcontext.h"
#include "physics/actorcontext.h"
#include "physics/physxstate.h"
#include "physics/utils.h"

using namespace physx;

namespace Physics
{

Util::Array<Constraint> JointContext::joints;
Ids::IdGenerationPool JointContext::jointPool;

/// PhysX needs a linear limit with some extent and a swing cone with some opening. A limited degree of
/// freedom without any room gets the smallest one, which is what a limit of 0 means
static const float MinLinearLimit = 0.001f;
static const float MinSwingLimit = 0.001f;

/// PhysX takes a twist limit inside of a full turn either way
static const float MaxTwistLimit = 2.0f * PxPi - 0.001f;

/// The damping of a motor, which is a velocity drive that reaches its velocity within a step unless the force
/// limit stops it. PhysX multiplies the damping with the target velocity, so PX_MAX_F32 overflows to infinity
/// for any velocity above 1 and the drive then pushes with its whole limit in one step. This is large enough
/// that the limit is what decides for bodies of any sensible mass, and leaves room for any sensible velocity
static const float MotorDamping = 1.0e15f;

//------------------------------------------------------------------------------
/**
    A twist limit PhysX accepts: inside of a full turn either way, with the upper end not below the lower
    one, and a bounce between 0 and 1.
*/
static PxJointAngularLimitPair
ToTwistLimit(float lower, float upper, float restitution)
{
    float const low = PxClamp(lower, -MaxTwistLimit, MaxTwistLimit);
    float const high = PxClamp(upper, low, MaxTwistLimit);
    PxJointAngularLimitPair limit(low, high);
    limit.restitution = PxClamp(restitution, 0.0f, 1.0f);
    return limit;
}

//------------------------------------------------------------------------------
/**
*/
static PxD6Motion::Enum
ToPxMotion(JointMotion motion)
{
    switch (motion)
    {
        case JointMotion_Locked:
            return PxD6Motion::eLOCKED;
        case JointMotion_Limited:
            return PxD6Motion::eLIMITED;
        case JointMotion_Free:
            return PxD6Motion::eFREE;
    }
    n_error("JointContext: unhandled joint motion %d", (int)motion);
    return PxD6Motion::eLOCKED;
}

//------------------------------------------------------------------------------
/**
    Apply everything of a description except the actors onto a PhysX joint.
*/
static void
ApplyJoint(PxJoint* pxJoint, const JointDescription& desc)
{
    // PhysX names the connected actor actor0 and the actor actor1
    pxJoint->setLocalPose(PxJointActorIndex::eACTOR0, Neb2PxTrans(desc.connectedFrame));
    pxJoint->setLocalPose(PxJointActorIndex::eACTOR1, Neb2PxTrans(desc.frame));
    pxJoint->setBreakForce(desc.breakForce > 0.0f ? desc.breakForce : PX_MAX_F32, desc.breakTorque > 0.0f ? desc.breakTorque : PX_MAX_F32);
    pxJoint->setConstraintFlag(PxConstraintFlag::eCOLLISION_ENABLED, desc.collideConnected);

    switch (desc.type)
    {
        case JointType_Distance:
        {
            PxDistanceJoint* distance = static_cast<PxDistanceJoint*>(pxJoint);
            distance->setMinDistance(desc.distance.minDistance);
            distance->setMaxDistance(desc.distance.maxDistance);
            distance->setTolerance(desc.distance.tolerance);
            distance->setStiffness(desc.distance.stiffness);
            distance->setDamping(desc.distance.damping);

            PxDistanceJointFlags flags = PxDistanceJointFlag::eMAX_DISTANCE_ENABLED;
            if (desc.distance.minDistance > 0.0f)
            {
                flags |= PxDistanceJointFlag::eMIN_DISTANCE_ENABLED;
            }
            if (desc.distance.stiffness > 0.0f)
            {
                flags |= PxDistanceJointFlag::eSPRING_ENABLED;
            }
            distance->setDistanceJointFlags(flags);
            break;
        }
        case JointType_Fixed:
        {
            PxD6Joint* d6 = static_cast<PxD6Joint*>(pxJoint);
            for (int axis = 0; axis < PxD6Axis::eCOUNT; axis++)
            {
                d6->setMotion((PxD6Axis::Enum)axis, PxD6Motion::eLOCKED);
            }
            break;
        }
        case JointType_Hinge:
        {
            PxD6Joint* d6 = static_cast<PxD6Joint*>(pxJoint);
            d6->setMotion(PxD6Axis::eX, PxD6Motion::eLOCKED);
            d6->setMotion(PxD6Axis::eY, PxD6Motion::eLOCKED);
            d6->setMotion(PxD6Axis::eZ, PxD6Motion::eLOCKED);
            d6->setMotion(PxD6Axis::eSWING1, PxD6Motion::eLOCKED);
            d6->setMotion(PxD6Axis::eSWING2, PxD6Motion::eLOCKED);
            d6->setMotion(PxD6Axis::eTWIST, desc.hinge.limitEnabled ? PxD6Motion::eLIMITED : PxD6Motion::eFREE);

            if (desc.hinge.limitEnabled)
            {
                d6->setTwistLimit(ToTwistLimit(desc.hinge.lowerLimit, desc.hinge.upperLimit, desc.hinge.limitBounce));
            }

            // The spring and the motor are one drive: force = stiffness * (target angle - angle) + damping * (target
            // velocity - velocity). A motor is a velocity drive whose damping is so large that the force limit is
            // what decides how hard it pushes
            float const damping = desc.hinge.motorEnabled ? MotorDamping : desc.hinge.damping;
            float const forceLimit = desc.hinge.motorEnabled ? desc.hinge.motorForce : PX_MAX_F32;
            float const velocity = desc.hinge.motorEnabled ? desc.hinge.motorVelocity : 0.0f;

            // The drive position is measured the way the twist angle is, as the actor relative to the connected
            // actor, but the drive velocity is the other way around, so its sign is turned to make a positive
            // velocity turn the angle the positive way
            d6->setAngularDriveConfig(PxD6AngularDriveConfig::eSWING_TWIST);
            d6->setDrive(PxD6Drive::eTWIST, PxD6JointDrive(desc.hinge.stiffness, damping, forceLimit));
            d6->setDrivePosition(PxTransform(PxQuat(desc.hinge.targetAngle, PxVec3(1.0f, 0.0f, 0.0f))));
            d6->setDriveVelocity(PxVec3(0.0f), PxVec3(-velocity, 0.0f, 0.0f));
            break;
        }
        case JointType_D6:
        {
            PxD6Joint* d6 = static_cast<PxD6Joint*>(pxJoint);
            JointDescription::D6Params const& params = desc.d6;
            d6->setMotion(PxD6Axis::eX, ToPxMotion(params.linearX));
            d6->setMotion(PxD6Axis::eY, ToPxMotion(params.linearY));
            d6->setMotion(PxD6Axis::eZ, ToPxMotion(params.linearZ));
            d6->setMotion(PxD6Axis::eTWIST, ToPxMotion(params.angularX));
            d6->setMotion(PxD6Axis::eSWING1, ToPxMotion(params.angularY));
            d6->setMotion(PxD6Axis::eSWING2, ToPxMotion(params.angularZ));

            // a single limit covers every limited linear axis
            if (params.linearX == JointMotion_Limited || params.linearY == JointMotion_Limited || params.linearZ == JointMotion_Limited)
            {
                PxSpring const spring(params.linearLimitStiffness, params.linearLimitDamping);
                d6->setDistanceLimit(PxJointLinearLimit(PxMax(params.linearLimit, MinLinearLimit), spring));
            }
            if (params.angularX == JointMotion_Limited)
            {
                d6->setTwistLimit(ToTwistLimit(params.twistLowerLimit, params.twistUpperLimit, 0.0f));
            }
            if (params.angularY == JointMotion_Limited || params.angularZ == JointMotion_Limited)
            {
                float const swingY = PxClamp(params.swingYLimit, MinSwingLimit, PxPi - MinSwingLimit);
                float const swingZ = PxClamp(params.swingZLimit, MinSwingLimit, PxPi - MinSwingLimit);
                d6->setSwingLimit(PxJointLimitCone(swingY, swingZ));
            }
            break;
        }
        default:
            n_error("JointContext: unhandled joint type %d", (int)desc.type);
            break;
    }
}

//------------------------------------------------------------------------------
/**
    The PhysX actor for one side of a joint. An invalid id is the world, which PhysX names with a null actor.
*/
static PxRigidActor*
ResolveJointActor(ActorId id)
{
    if (id.id == Ids::InvalidId32)
    {
        return nullptr;
    }
    n_assert(ActorContext::IsValid(id));
    return ActorContext::GetPxActor(id);
}

//------------------------------------------------------------------------------
/**
    Take a joint off the list an actor keeps. A side attached to the world or to an actor which is
    already gone has no list.

    A body the joint held can be asleep, and PhysX does not wake it when the joint goes away, so a
    body hanging from a released joint would stay in the air. It is woken here, because every joint
    which leaves an actor leaves it free to move in some way it was not before.
*/
static void
DetachFromActor(ActorId actorId, ConstraintId joint)
{
    if (actorId.id == Ids::InvalidId32 || !ActorContext::IsValid(actorId))
    {
        return;
    }

    Actor& actor = ActorContext::GetActor(actorId);
    IndexT const index = actor.joints.FindIndex(joint);
    if (index != InvalidIndex)
    {
        actor.joints.EraseIndexSwap(index);
    }

    PxRigidDynamic* body = ActorContext::GetPxActor(actorId)->is<PxRigidDynamic>();
    if (body != nullptr && body->getScene() != nullptr && !body->getRigidBodyFlags().isSet(PxRigidBodyFlag::eKINEMATIC))
    {
        body->wakeUp();
    }
}

//------------------------------------------------------------------------------
/**
*/
ConstraintId
JointContext::CreateJoint(const JointDescription& desc)
{
    n_assert(ActorContext::IsValid(desc.actor));
    n_assert(desc.actor.id != desc.connectedActor.id);

    PxRigidActor* actor = ResolveJointActor(desc.actor);
    PxRigidActor* connected = ResolveJointActor(desc.connectedActor);

    PxJoint* pxJoint = nullptr;
    if (desc.type == JointType_Distance)
    {
        pxJoint = PxDistanceJointCreate(*state.physics, connected, Neb2PxTrans(desc.connectedFrame), actor, Neb2PxTrans(desc.frame));
    }
    else
    {
        pxJoint = PxD6JointCreate(*state.physics, connected, Neb2PxTrans(desc.connectedFrame), actor, Neb2PxTrans(desc.frame));
    }
    n_assert(pxJoint != nullptr);

    ConstraintId id;
    bool const allocated = JointContext::jointPool.Allocate(id.id);
    Ids::Id24 const index = Ids::Index(id.id);
    if (allocated)
    {
        JointContext::joints.Append(Constraint());
        n_assert(index == JointContext::joints.Size() - 1);
    }

    Constraint& joint = JointContext::joints[index];
    joint.id = id;
    joint.res = Ids::InvalidId32;
    joint.joint = pxJoint;
    joint.desc = desc;
    pxJoint->userData = (void*)(uintptr_t)id.id;

    // the debug renderer only draws the joints which ask for it
    pxJoint->setConstraintFlag(PxConstraintFlag::eVISUALIZATION, true);

    // A motor force is a torque, not an impulse for each step. PhysX documents this as the default, but a
    // joint made by the extensions starts without the flag, which makes the limit depend on the step size
    pxJoint->setConstraintFlag(PxConstraintFlag::eDRIVE_LIMITS_ARE_FORCES, true);

    ActorContext::GetActor(desc.actor).joints.Append(id);
    if (connected != nullptr)
    {
        ActorContext::GetActor(desc.connectedActor).joints.Append(id);
    }

    ApplyJoint(pxJoint, desc);
    return id;
}

//------------------------------------------------------------------------------
/**
    PhysX can move a joint to other actors, so only the type needs a new joint, and that is what the
    caller has to make instead.
*/
void
JointContext::UpdateJoint(ConstraintId id, const JointDescription& desc)
{
    n_assert(JointContext::IsValid(id));
    n_assert(ActorContext::IsValid(desc.actor));
    n_assert(desc.actor.id != desc.connectedActor.id);

    Constraint& joint = JointContext::joints[Ids::Index(id.id)];
    n_assert2(joint.desc.type == desc.type, "JointContext: a joint cannot change its type, destroy it and create a new one");

    if (joint.desc.actor.id != desc.actor.id || joint.desc.connectedActor.id != desc.connectedActor.id)
    {
        DetachFromActor(joint.desc.actor, id);
        DetachFromActor(joint.desc.connectedActor, id);

        PxRigidActor* actor = ResolveJointActor(desc.actor);
        PxRigidActor* connected = ResolveJointActor(desc.connectedActor);
        joint.joint->setActors(connected, actor);

        ActorContext::GetActor(desc.actor).joints.Append(id);
        if (connected != nullptr)
        {
            ActorContext::GetActor(desc.connectedActor).joints.Append(id);
        }
    }

    joint.desc = desc;
    ApplyJoint(joint.joint, desc);
}

//------------------------------------------------------------------------------
/**
*/
void
JointContext::DestroyJoint(ConstraintId id)
{
    n_assert(JointContext::IsValid(id));
    Constraint& joint = JointContext::joints[Ids::Index(id.id)];

    DetachFromActor(joint.desc.actor, id);
    DetachFromActor(joint.desc.connectedActor, id);

    joint.joint->release();
    joint.joint = nullptr;
    JointContext::jointPool.Deallocate(id.id);
}

//------------------------------------------------------------------------------
/**
*/
void
JointContext::DestroyJointsOfActor(ActorId actorId)
{
    Actor& actor = ActorContext::GetActor(actorId);

    // destroying a joint takes it off the list
    while (!actor.joints.IsEmpty())
    {
        JointContext::DestroyJoint(actor.joints.Back());
    }
}

//------------------------------------------------------------------------------
/**
*/
Constraint&
JointContext::GetJoint(ConstraintId id)
{
    n_assert(JointContext::IsValid(id));
    return JointContext::joints[Ids::Index(id.id)];
}

//------------------------------------------------------------------------------
/**
*/
bool
JointContext::IsBroken(ConstraintId id)
{
    return JointContext::GetJoint(id).joint->getConstraintFlags().isSet(PxConstraintFlag::eBROKEN);
}

//------------------------------------------------------------------------------
/**
*/
float
JointContext::GetTwistAngle(ConstraintId id)
{
    Constraint const& joint = JointContext::GetJoint(id);
    n_assert2(joint.desc.type != JointType_Distance, "JointContext: a distance joint has no twist axis");
    return static_cast<PxD6Joint*>(joint.joint)->getTwistAngle();
}

} // namespace Physics
