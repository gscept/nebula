#pragma once
//------------------------------------------------------------------------------
/**
    @class Physics::JointContext

    Joints between physics actors, or between an actor and the world.

    A joint is created from a JointDescription. The actor context releases the joints attached to an
    actor before it releases the actor, because PhysX takes a joint out of the scene when one of its actors
    goes away and the joint would be left behind, constraining nothing.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "physicsinterface.h"
#include "ids/idgenerationpool.h"

namespace Physics
{

class JointContext
{
public:
    /// create a joint from plain data. Both actors have to be in the same scene
    static ConstraintId CreateJoint(const JointDescription& desc);
    /// apply a description onto an existing joint. The type is what decides the PhysX joint, so it cannot change
    static void UpdateJoint(ConstraintId id, const JointDescription& desc);
    /// release a joint
    static void DestroyJoint(ConstraintId id);
    /// release every joint attached to an actor, on either side
    static void DestroyJointsOfActor(ActorId actor);

    ///
    static bool IsValid(ConstraintId id);
    ///
    static Constraint& GetJoint(ConstraintId id);
    /// true when the force or the torque on the joint went over what it was given. A broken joint constrains nothing
    static bool IsBroken(ConstraintId id);
    /// the rotation of the actor relative to the connected actor around the X axis of the joint frame, in radians. This is the angle of a hinge
    static float GetTwistAngle(ConstraintId id);

private:
    static Util::Array<Constraint> joints;
    static Ids::IdGenerationPool jointPool;
};

//------------------------------------------------------------------------------
/**
*/
inline bool
JointContext::IsValid(ConstraintId id)
{
    return JointContext::jointPool.IsValid(id.id);
}

} // namespace Physics
