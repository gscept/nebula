//------------------------------------------------------------------------------
//  @file jointtest.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "stdneb.h"
#include "testbase/testcase.h"
#include "jointtest.h"

#include "physicsinterface.h"
#include "physics/physxstate.h"
#include "physics/actorcontext.h"
#include "physics/jointcontext.h"

#include "PxPhysicsAPI.h"

using namespace physx;

namespace Test
{
__ImplementClass(Test::JointTest, 'JNTC', Test::TestCase);

static const float Step = 1.0f / 60.0f;

//------------------------------------------------------------------------------
/**
    A dynamic unit box, which weighs one kilogram with the fallback material.
*/
static Physics::ActorId
CreateBox(IndexT scene, const Math::vec3& position, bool useGravity, uint64_t userData)
{
    Physics::BodyDescription body;
    body.type = Physics::Dynamic;
    body.scene = scene;
    body.useGravity = useGravity;
    body.transform = Math::transform(position);
    body.userData = userData;
    Physics::ActorId const actor = Physics::ActorContext::CreateActor(body);

    Physics::ColliderDescription collider;
    collider.type = Physics::ColliderType_Box;
    collider.boxExtents = Math::vec3(0.5f, 0.5f, 0.5f);
    Physics::ActorContext::AddShape(actor, collider);
    return actor;
}

//------------------------------------------------------------------------------
/**
*/
static Math::vec3
PositionOf(Physics::ActorId actor)
{
    Math::vec3 position;
    Math::quat orientation;
    Physics::ActorContext::GetPositionOrientation(actor, position, orientation);
    return position;
}

//------------------------------------------------------------------------------
/**
*/
static void
StepScene(IndexT scene, int steps)
{
    for (int i = 0; i < steps; i++)
    {
        Physics::state.Step(Step, scene);
    }
}

//------------------------------------------------------------------------------
/**
    A joint of a type attached to the world at where the body is now, so that it starts out satisfied.
*/
static Physics::JointDescription
WorldJoint(Physics::JointType type, Physics::ActorId actor)
{
    Physics::JointDescription desc;
    desc.type = type;
    desc.actor = actor;
    desc.connectedFrame = Math::transform(PositionOf(actor));
    return desc;
}

//------------------------------------------------------------------------------
/**
*/
void
JointTest::Run()
{
    Physics::state.Setup();

    // The fallback material is created by Physics::Setup(), which needs the resource server, so it is
    // created here instead
    Physics::state.FallbackMaterial.material = Physics::state.physics->createMaterial(0.7f, 0.7f, 0.3f);
    Physics::state.FallbackMaterial.density = 1.0f;

    IndexT const sceneIndex = Physics::CreateScene();
    Physics::Scene& scene = Physics::GetScene(sceneIndex);

    // A fixed joint holds a falling body where it is
    Physics::ActorId const fixedBody = CreateBox(sceneIndex, Math::vec3(0.0f, 5.0f, 0.0f), true, 1);
    Physics::ConstraintId const fixed = Physics::JointContext::CreateJoint(WorldJoint(Physics::JointType_Fixed, fixedBody));
    VERIFY(Physics::JointContext::IsValid(fixed));
    VERIFY(Physics::ActorContext::GetActor(fixedBody).joints.Size() == 1);
    StepScene(sceneIndex, 60);
    VERIFY(Math::nearequal(PositionOf(fixedBody).y, 5.0f, 0.01f));

    // A distance joint without a spring is a rope: the body falls until the anchors are the maximum distance apart
    Physics::ActorId const ropeBody = CreateBox(sceneIndex, Math::vec3(10.0f, 9.0f, 0.0f), true, 2);
    Physics::JointDescription rope;
    rope.type = Physics::JointType_Distance;
    rope.actor = ropeBody;
    rope.connectedFrame = Math::transform(Math::vec3(10.0f, 10.0f, 0.0f));
    rope.distance.maxDistance = 2.0f;
    rope.distance.stiffness = 0.0f;
    rope.distance.damping = 0.0f;
    Physics::ConstraintId const ropeJoint = Physics::JointContext::CreateJoint(rope);
    StepScene(sceneIndex, 120);
    float const ropeLength = Math::length(PositionOf(ropeBody) - Math::vec3(10.0f, 10.0f, 0.0f));
    VERIFY(ropeLength < 2.1f);
    VERIFY(ropeLength > 1.8f);

    // With a spring the anchors are pulled towards the maximum distance, which is 0 here, and gravity only
    // pulls them apart by what the spring gives
    Physics::ActorId const springBody = CreateBox(sceneIndex, Math::vec3(20.0f, 8.0f, 0.0f), true, 3);
    Physics::JointDescription spring;
    spring.type = Physics::JointType_Distance;
    spring.actor = springBody;
    spring.connectedFrame = Math::transform(Math::vec3(20.0f, 10.0f, 0.0f));
    spring.distance.maxDistance = 0.0f;
    spring.distance.stiffness = 200.0f;
    spring.distance.damping = 20.0f;
    Physics::JointContext::CreateJoint(spring);
    StepScene(sceneIndex, 300);
    float const springLength = Math::length(PositionOf(springBody) - Math::vec3(20.0f, 10.0f, 0.0f));
    VERIFY(springLength < 0.3f);

    // A hinge motor turns the body around the X axis of the joint frame. The body has no gravity, so the
    // only thing turning it is the motor. A positive velocity turns it the positive way around the axis,
    // and the angle the joint reports grows the same way. The velocity is above 1 radian per second, which
    // is where a motor with an unbounded damping overflows
    Physics::ActorId const motorBody = CreateBox(sceneIndex, Math::vec3(30.0f, 5.0f, 0.0f), false, 4);
    Physics::JointDescription motor = WorldJoint(Physics::JointType_Hinge, motorBody);
    motor.hinge.motorEnabled = true;
    motor.hinge.motorVelocity = 2.5f;
    motor.hinge.motorForce = 1000.0f;
    Physics::ConstraintId const motorJoint = Physics::JointContext::CreateJoint(motor);
    StepScene(sceneIndex, 1);
    VERIFY(Math::nearequal(Physics::ActorContext::GetAngularVelocity(motorBody).x, 2.5f, 0.05f));
    StepScene(sceneIndex, 29);
    Math::vector const motorVelocity = Physics::ActorContext::GetAngularVelocity(motorBody);
    VERIFY(Math::nearequal(motorVelocity.x, 2.5f, 0.05f));
    VERIFY(Math::nearequal(motorVelocity.y, 0.0f, 0.01f));
    VERIFY(Math::nearequal(motorVelocity.z, 0.0f, 0.01f));
    float const motorAngle = Physics::JointContext::GetTwistAngle(motorJoint);
    VERIFY(motorAngle > 1.15f && motorAngle < 1.3f);
    VERIFY(Math::nearequal(PositionOf(motorBody).y, 5.0f, 0.01f));

    // A motor too weak for the speed gets there slowly. The force limit is a torque, a box of a kilogram with
    // a meter edge has an inertia of a sixth, so a torque of 1 turns it 6 radians per second faster each second
    Physics::ActorId const weakMotorBody = CreateBox(sceneIndex, Math::vec3(35.0f, 5.0f, 0.0f), false, 12);
    Physics::JointDescription weakMotor = WorldJoint(Physics::JointType_Hinge, weakMotorBody);
    weakMotor.hinge.motorEnabled = true;
    weakMotor.hinge.motorVelocity = 100.0f;
    weakMotor.hinge.motorForce = 1.0f;
    Physics::JointContext::CreateJoint(weakMotor);
    StepScene(sceneIndex, 30);
    VERIFY(Math::nearequal(Physics::ActorContext::GetAngularVelocity(weakMotorBody).x, 3.0f, 0.1f));

    // Updating a joint keeps it. The motor is turned around and the body follows
    motor.hinge.motorVelocity = -2.5f;
    Physics::JointContext::UpdateJoint(motorJoint, motor);
    VERIFY(Physics::JointContext::IsValid(motorJoint));
    StepScene(sceneIndex, 30);
    VERIFY(Math::nearequal(Physics::ActorContext::GetAngularVelocity(motorBody).x, -2.5f, 0.05f));

    // A limit stops the motor at the upper end
    Physics::ActorId const limitBody = CreateBox(sceneIndex, Math::vec3(40.0f, 5.0f, 0.0f), false, 5);
    Physics::JointDescription limited = WorldJoint(Physics::JointType_Hinge, limitBody);
    limited.hinge.limitEnabled = true;
    limited.hinge.lowerLimit = -0.5f;
    limited.hinge.upperLimit = 0.5f;
    limited.hinge.motorEnabled = true;
    limited.hinge.motorVelocity = 2.0f;
    limited.hinge.motorForce = 1000.0f;
    Physics::ConstraintId const limitJoint = Physics::JointContext::CreateJoint(limited);
    StepScene(sceneIndex, 120);
    float const limitAngle = Physics::JointContext::GetTwistAngle(limitJoint);
    VERIFY(limitAngle < 0.55f && limitAngle > 0.4f);

    // A spring turns the body to the target angle
    Physics::ActorId const hingeSpringBody = CreateBox(sceneIndex, Math::vec3(50.0f, 5.0f, 0.0f), false, 6);
    Physics::JointDescription hingeSpring = WorldJoint(Physics::JointType_Hinge, hingeSpringBody);
    hingeSpring.hinge.stiffness = 20.0f;
    hingeSpring.hinge.damping = 2.0f;
    hingeSpring.hinge.targetAngle = 0.7f;
    Physics::ConstraintId const hingeSpringJoint = Physics::JointContext::CreateJoint(hingeSpring);
    StepScene(sceneIndex, 300);
    VERIFY(Math::nearequal(Physics::JointContext::GetTwistAngle(hingeSpringJoint), 0.7f, 0.05f));

    // A D6 joint with its linear axes limited and its angular axes free is a rope with a single limit. The
    // body is pushed up and away and stops at the limit, wherever it is pushed to
    Physics::ActorId const balloonBody = CreateBox(sceneIndex, Math::vec3(60.0f, 5.0f, 0.0f), false, 7);
    Physics::JointDescription balloon = WorldJoint(Physics::JointType_D6, balloonBody);
    balloon.d6.linearX = Physics::JointMotion_Limited;
    balloon.d6.linearY = Physics::JointMotion_Limited;
    balloon.d6.linearZ = Physics::JointMotion_Limited;
    balloon.d6.angularX = Physics::JointMotion_Free;
    balloon.d6.angularY = Physics::JointMotion_Free;
    balloon.d6.angularZ = Physics::JointMotion_Free;
    balloon.d6.linearLimit = 1.5f;
    Physics::JointContext::CreateJoint(balloon);
    for (int i = 0; i < 120; i++)
    {
        Physics::ActorContext::GetPxDynamic(balloonBody)->addForce(PxVec3(5.0f, 20.0f, 0.0f));
        Physics::state.Step(Step, sceneIndex);
    }
    float const balloonDistance = Math::length(PositionOf(balloonBody) - Math::vec3(60.0f, 5.0f, 0.0f));
    VERIFY(balloonDistance < 1.6f);
    VERIFY(balloonDistance > 1.3f);

    // With the linear axes locked and the angular axes free it is a ball joint: the anchor stays where it is
    // while the body swings around it under gravity
    Physics::ActorId const ballBody = CreateBox(sceneIndex, Math::vec3(70.0f, 5.0f, 0.0f), true, 8);
    Physics::JointDescription ball;
    ball.type = Physics::JointType_D6;
    ball.actor = ballBody;
    ball.frame = Math::transform(Math::vec3(1.0f, 0.0f, 0.0f));
    ball.connectedFrame = Math::transform(Math::vec3(71.0f, 5.0f, 0.0f));
    ball.d6.angularX = Physics::JointMotion_Free;
    ball.d6.angularY = Physics::JointMotion_Free;
    ball.d6.angularZ = Physics::JointMotion_Free;
    Physics::JointContext::CreateJoint(ball);
    float lowest = 5.0f;
    float worstReach = 0.0f;
    for (int i = 0; i < 60; i++)
    {
        Physics::state.Step(Step, sceneIndex);
        Math::vec3 const ballPosition = PositionOf(ballBody);
        lowest = Math::min(lowest, ballPosition.y);
        worstReach = Math::max(worstReach, Math::abs(Math::length(ballPosition - Math::vec3(71.0f, 5.0f, 0.0f)) - 1.0f));
    }
    // it swings through the bottom, which is a meter below the anchor
    VERIFY(lowest < 4.1f);
    VERIFY(worstReach < 0.02f);

    // A joint which is too weak for the weight it holds breaks. The break is reported on the step it happens,
    // with the user data of the description
    Physics::ActorId const weakBody = CreateBox(sceneIndex, Math::vec3(80.0f, 5.0f, 0.0f), true, 9);
    Physics::JointDescription weak = WorldJoint(Physics::JointType_Fixed, weakBody);
    weak.breakForce = 1.0f;
    weak.userData = 77;
    Physics::ConstraintId const weakJoint = Physics::JointContext::CreateJoint(weak);
    bool reported = false;
    for (int i = 0; i < 10; i++)
    {
        Physics::state.Step(Step, sceneIndex);
        for (Physics::JointBreakEvent const& event : scene.jointBreakBuffer)
        {
            VERIFY(event.joint == weakJoint);
            VERIFY(event.userData == 77);
            reported = true;
        }
    }
    VERIFY(reported);
    VERIFY(Physics::JointContext::IsBroken(weakJoint));
    VERIFY(!Physics::JointContext::IsBroken(fixed));
    StepScene(sceneIndex, 30);
    VERIFY(PositionOf(weakBody).y < 4.0f);

    // A joint between two bodies is released with either of them, and leaves the other one's list
    Physics::ActorId const first = CreateBox(sceneIndex, Math::vec3(90.0f, 5.0f, 0.0f), false, 10);
    Physics::ActorId const second = CreateBox(sceneIndex, Math::vec3(92.0f, 5.0f, 0.0f), false, 11);
    Physics::JointDescription pair;
    pair.type = Physics::JointType_Fixed;
    pair.actor = second;
    pair.connectedActor = first;
    pair.connectedFrame = Math::transform(Math::vec3(2.0f, 0.0f, 0.0f));
    Physics::ConstraintId const pairJoint = Physics::JointContext::CreateJoint(pair);
    VERIFY(Physics::ActorContext::GetActor(first).joints.Size() == 1);
    VERIFY(Physics::ActorContext::GetActor(second).joints.Size() == 1);

    // Moving the joint to the world takes it off the first body
    Physics::JointDescription moved = pair;
    moved.connectedActor = Physics::ActorId();
    moved.connectedFrame = Math::transform(Math::vec3(92.0f, 5.0f, 0.0f));
    Physics::JointContext::UpdateJoint(pairJoint, moved);
    VERIFY(Physics::ActorContext::GetActor(first).joints.Size() == 0);
    VERIFY(Physics::ActorContext::GetActor(second).joints.Size() == 1);

    Physics::JointContext::UpdateJoint(pairJoint, pair);
    VERIFY(Physics::ActorContext::GetActor(first).joints.Size() == 1);

    Physics::ActorContext::DiscardActor(first);
    VERIFY(!Physics::JointContext::IsValid(pairJoint));
    VERIFY(Physics::ActorContext::GetActor(second).joints.Size() == 0);

    // Destroying a joint frees its slot, and the body it held falls
    Physics::JointContext::DestroyJoint(fixed);
    VERIFY(!Physics::JointContext::IsValid(fixed));
    VERIFY(Physics::ActorContext::GetActor(fixedBody).joints.Size() == 0);
    StepScene(sceneIndex, 30);
    VERIFY(PositionOf(fixedBody).y < 4.0f);

    Physics::ActorId const bodies[] = { fixedBody, ropeBody, springBody, motorBody, weakMotorBody, limitBody, hingeSpringBody, balloonBody, ballBody, weakBody, second };
    for (Physics::ActorId const body : bodies)
    {
        Physics::ActorContext::DiscardActor(body);
    }
    VERIFY(!Physics::JointContext::IsValid(ropeJoint));
    VERIFY(!Physics::JointContext::IsValid(motorJoint));

    Physics::DestroyScene(sceneIndex);
    Physics::state.Shutdown();
}

} // namespace Test
//------------------------------------------------------------------------------
