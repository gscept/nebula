//------------------------------------------------------------------------------
//  @file triggertest.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "stdneb.h"
#include "testbase/testcase.h"
#include "triggertest.h"

#include "physicsinterface.h"
#include "physics/physxstate.h"
#include "physics/actorcontext.h"
#include "physics/scenequery.h"

#include "PxPhysicsAPI.h"

using namespace physx;

namespace Test
{
__ImplementClass(Test::TriggerTest, 'TGTC', Test::TestCase);

//------------------------------------------------------------------------------
/**
    One event read from the scene's buffer, or null when the buffer has fewer than index entries.
*/
static const Physics::TriggerEvent*
EventAt(const Physics::Scene& scene, SizeT index)
{
    if (index >= scene.triggerEventBuffer.Size())
        return nullptr;
    return &scene.triggerEventBuffer[index];
}

//------------------------------------------------------------------------------
/**
    Whether an overlap result names this shape.
*/
static bool
HitsName(const Physics::OverlapHit* hits, uint32_t count, uint32_t shapeId)
{
    for (uint32_t i = 0; i < count; i++)
    {
        if (hits[i].shapeId == shapeId)
            return true;
    }
    return false;
}

//------------------------------------------------------------------------------
/**
*/
void
TriggerTest::Run()
{
    const float step = 1.0f / 60.0f;
    const Math::quat noRotation(0.0f, 0.0f, 0.0f, 1.0f);

    Physics::state.Setup();

    // The fallback material is created by Physics::Setup(), which needs the resource server, so it is
    // created here instead
    Physics::state.FallbackMaterial.material = Physics::state.physics->createMaterial(0.7f, 0.7f, 0.3f);
    Physics::state.FallbackMaterial.density = 1.0f;

    IndexT sceneIndex = Physics::CreateScene();
    Physics::Scene& scene = Physics::GetScene(sceneIndex);

    // The words the marker puts on the shape: word2 is the set of groups the volume accepts and word3
    // bit 0 is whether it reports the overlap ending
    Physics::BodyDescription volumeBody;
    volumeBody.type = Physics::Static;
    volumeBody.scene = sceneIndex;
    volumeBody.transform = Math::transform(Math::vec3(0.0f, 0.0f, 0.0f));
    volumeBody.userData = 100;

    Physics::ActorId volumeActor = Physics::ActorContext::CreateActor(volumeBody);
    VERIFY(Physics::ActorContext::IsValid(volumeActor));

    Physics::ColliderDescription volumeCollider;
    volumeCollider.type = Physics::ColliderType_Box;
    volumeCollider.boxExtents = Math::vec3(1.0f, 1.0f, 1.0f);
    volumeCollider.isTrigger = true;

    Physics::ShapeId volume = Physics::ActorContext::AddShape(volumeActor, volumeCollider);
    VERIFY(Physics::ActorContext::IsValidShape(volume));

    PxShape* pxVolume = Physics::ActorContext::GetShape(volume).shape;
    VERIFY(pxVolume != nullptr);
    if (pxVolume != nullptr)
    {
        VERIFY(pxVolume->getFlags().isSet(PxShapeFlag::eTRIGGER_SHAPE));
        VERIFY(pxVolume->getSimulationFilterData().word2 == 0xFFFFFFFF);
        VERIFY(pxVolume->getSimulationFilterData().word3 == 1);
    }

    // A dynamic sphere with gravity off. PhysX never filters a pair of two static actors, so the moving
    // side has to be a body. Gravity is off so the test does not depend on where the body ends up, and the
    // body is dynamic rather than kinematic because a kinematic one is moved by setKinematicTarget, which
    // the broad phase only sees on the step after the call
    Physics::BodyDescription moverBody;
    moverBody.type = Physics::Dynamic;
    moverBody.useGravity = false;
    moverBody.scene = sceneIndex;
    moverBody.transform = Math::transform(Math::vec3(0.0f, 5.0f, 0.0f));
    moverBody.userData = 200;
    Physics::ActorId moverActor = Physics::ActorContext::CreateActor(moverBody);
    VERIFY(Physics::ActorContext::IsValid(moverActor));

    Physics::ColliderDescription moverCollider;
    moverCollider.type = Physics::ColliderType_Sphere;
    moverCollider.sphereRadius = 0.5f;

    Physics::ShapeId mover = Physics::ActorContext::AddShape(moverActor, moverCollider);
    VERIFY(Physics::ActorContext::IsValidShape(mover));

    // Not overlapping yet, so the step reports nothing
    Physics::state.Step(step, sceneIndex);
    VERIFY(scene.triggerEventBuffer.Size() == 0);

    // Into the volume. The event is reported on the step the overlap is first found
    Physics::ActorContext::SetPositionOrientation(moverActor, Math::vec3(0.0f, 0.5f, 0.0f), noRotation);
    Physics::state.Step(step, sceneIndex);
    VERIFY(scene.triggerEventBuffer.Size() == 1);

    const Physics::TriggerEvent* enter = EventAt(scene, 0);
    VERIFY(enter != nullptr);
    if (enter != nullptr)
    {
        VERIFY(enter->entity == 100);
        VERIFY(enter->otherEntity == 200);
        VERIFY(enter->shapeId == volume.id);
        VERIFY(enter->otherShapeId == mover.id);
        VERIFY(enter->status == Physics::TriggerStatus_Enter);
    }

    // Staying inside reports nothing, because PhysX has no persist report for a trigger pair
    Physics::state.Step(step, sceneIndex);
    VERIFY(scene.triggerEventBuffer.Size() == 0);

    // Out again
    Physics::ActorContext::SetPositionOrientation(moverActor, Math::vec3(0.0f, 5.0f, 0.0f), noRotation);
    Physics::state.Step(step, sceneIndex);
    VERIFY(scene.triggerEventBuffer.Size() == 1);

    const Physics::TriggerEvent* exit = EventAt(scene, 0);
    VERIFY(exit != nullptr);
    if (exit != nullptr)
    {
        VERIFY(exit->status == Physics::TriggerStatus_Exit);
        VERIFY(exit->entity == 100);
        VERIFY(exit->otherEntity == 200);
        VERIFY(exit->shapeId == volume.id);
        VERIFY(exit->otherShapeId == mover.id);
    }

    // A group is matched as a bitmask, so a volume that accepts bit 3 reports a body of group 8 and not
    // one of group 4
    Physics::BodyDescription maskedBody;
    maskedBody.type = Physics::Static;
    maskedBody.scene = sceneIndex;
    maskedBody.transform = Math::transform(Math::vec3(20.0f, 0.0f, 0.0f));
    maskedBody.userData = 300;

    Physics::ActorId maskedActor = Physics::ActorContext::CreateActor(maskedBody);
    VERIFY(Physics::ActorContext::IsValid(maskedActor));

    Physics::ColliderDescription maskedCollider;
    maskedCollider.type = Physics::ColliderType_Box;
    maskedCollider.boxExtents = Math::vec3(1.0f, 1.0f, 1.0f);
    maskedCollider.isTrigger = true;
    maskedCollider.mask = (1u << 3);

    Physics::ShapeId maskedVolume = Physics::ActorContext::AddShape(maskedActor, maskedCollider);
    VERIFY(Physics::ActorContext::IsValidShape(maskedVolume));

    Physics::BodyDescription acceptedBody;
    acceptedBody.type = Physics::Dynamic;
    acceptedBody.useGravity = false;
    acceptedBody.scene = sceneIndex;
    acceptedBody.transform = Math::transform(Math::vec3(20.0f, 5.0f, 0.0f));
    acceptedBody.collisionGroup = 8;
    acceptedBody.userData = 400;

    Physics::ActorId acceptedActor = Physics::ActorContext::CreateActor(acceptedBody);
    VERIFY(Physics::ActorContext::IsValid(acceptedActor));

    Physics::ColliderDescription acceptedCollider;
    acceptedCollider.type = Physics::ColliderType_Sphere;
    acceptedCollider.sphereRadius = 0.5f;

    Physics::ShapeId accepted = Physics::ActorContext::AddShape(acceptedActor, acceptedCollider);
    VERIFY(Physics::ActorContext::IsValidShape(accepted));

    Physics::state.Step(step, sceneIndex);
    VERIFY(scene.triggerEventBuffer.Size() == 0);

    Physics::ActorContext::SetPositionOrientation(acceptedActor, Math::vec3(20.0f, 0.5f, 0.0f), noRotation);
    Physics::state.Step(step, sceneIndex);
    VERIFY(scene.triggerEventBuffer.Size() == 1);

    const Physics::TriggerEvent* masked = EventAt(scene, 0);
    VERIFY(masked != nullptr);
    if (masked != nullptr)
    {
        VERIFY(masked->entity == 300);
        VERIFY(masked->otherEntity == 400);
        VERIFY(masked->shapeId == maskedVolume.id);
        VERIFY(masked->otherShapeId == accepted.id);
    }

    // A body of a group the volume does not accept is not reported, even when it is inside the volume.
    // This volume is put somewhere else, so the accepted body is not sitting inside it as well
    Physics::BodyDescription rejectedVolumeBody;
    rejectedVolumeBody.type = Physics::Static;
    rejectedVolumeBody.scene = sceneIndex;
    rejectedVolumeBody.transform = Math::transform(Math::vec3(60.0f, 0.0f, 0.0f));
    rejectedVolumeBody.userData = 500;

    Physics::ActorId rejectedVolumeActor = Physics::ActorContext::CreateActor(rejectedVolumeBody);
    VERIFY(Physics::ActorContext::IsValid(rejectedVolumeActor));

    Physics::ColliderDescription rejectedVolumeCollider;
    rejectedVolumeCollider.type = Physics::ColliderType_Box;
    rejectedVolumeCollider.boxExtents = Math::vec3(1.0f, 1.0f, 1.0f);
    rejectedVolumeCollider.isTrigger = true;
    rejectedVolumeCollider.mask = (1u << 3);

    Physics::ShapeId rejectedVolume = Physics::ActorContext::AddShape(rejectedVolumeActor, rejectedVolumeCollider);
    VERIFY(Physics::ActorContext::IsValidShape(rejectedVolume));

    Physics::BodyDescription rejectedBody;
    rejectedBody.type = Physics::Dynamic;
    rejectedBody.useGravity = false;
    rejectedBody.scene = sceneIndex;
    rejectedBody.transform = Math::transform(Math::vec3(60.0f, 5.0f, 0.0f));
    rejectedBody.collisionGroup = 4;
    rejectedBody.userData = 501;

    Physics::ActorId rejectedActor = Physics::ActorContext::CreateActor(rejectedBody);
    VERIFY(Physics::ActorContext::IsValid(rejectedActor));

    Physics::ColliderDescription rejectedCollider;
    rejectedCollider.type = Physics::ColliderType_Sphere;
    rejectedCollider.sphereRadius = 0.5f;

    Physics::ShapeId rejected = Physics::ActorContext::AddShape(rejectedActor, rejectedCollider);
    VERIFY(Physics::ActorContext::IsValidShape(rejected));

    Physics::ActorContext::SetPositionOrientation(rejectedActor, Math::vec3(60.0f, 0.5f, 0.0f), noRotation);
    Physics::state.Step(step, sceneIndex);
    VERIFY(scene.triggerEventBuffer.Size() == 0);

    // A volume that does not ask for the exit only reports the start
    Physics::BodyDescription enterOnlyBody;
    enterOnlyBody.type = Physics::Static;
    enterOnlyBody.scene = sceneIndex;
    enterOnlyBody.transform = Math::transform(Math::vec3(40.0f, 0.0f, 0.0f));
    enterOnlyBody.userData = 600;

    Physics::ActorId enterOnlyActor = Physics::ActorContext::CreateActor(enterOnlyBody);
    VERIFY(Physics::ActorContext::IsValid(enterOnlyActor));

    Physics::ColliderDescription enterOnlyCollider;
    enterOnlyCollider.type = Physics::ColliderType_Box;
    enterOnlyCollider.boxExtents = Math::vec3(1.0f, 1.0f, 1.0f);
    enterOnlyCollider.isTrigger = true;
    enterOnlyCollider.reportExit = false;

    Physics::ShapeId enterOnly = Physics::ActorContext::AddShape(enterOnlyActor, enterOnlyCollider);
    VERIFY(Physics::ActorContext::IsValidShape(enterOnly));

    PxShape* pxEnterOnly = Physics::ActorContext::GetShape(enterOnly).shape;
    VERIFY(pxEnterOnly != nullptr);
    if (pxEnterOnly != nullptr)
        VERIFY(pxEnterOnly->getSimulationFilterData().word3 == 0);

    Physics::BodyDescription leaverBody;
    leaverBody.type = Physics::Dynamic;
    leaverBody.useGravity = false;
    leaverBody.scene = sceneIndex;
    leaverBody.transform = Math::transform(Math::vec3(40.0f, 5.0f, 0.0f));
    leaverBody.userData = 700;

    Physics::ActorId leaverActor = Physics::ActorContext::CreateActor(leaverBody);
    VERIFY(Physics::ActorContext::IsValid(leaverActor));

    Physics::ColliderDescription leaverCollider;
    leaverCollider.type = Physics::ColliderType_Sphere;
    leaverCollider.sphereRadius = 0.5f;

    Physics::ShapeId leaver = Physics::ActorContext::AddShape(leaverActor, leaverCollider);
    VERIFY(Physics::ActorContext::IsValidShape(leaver));

    Physics::ActorContext::SetPositionOrientation(leaverActor, Math::vec3(40.0f, 0.5f, 0.0f), noRotation);
    Physics::state.Step(step, sceneIndex);
    VERIFY(scene.triggerEventBuffer.Size() == 1);

    const Physics::TriggerEvent* onlyEnter = EventAt(scene, 0);
    VERIFY(onlyEnter != nullptr);
    if (onlyEnter != nullptr)
        VERIFY(onlyEnter->status == Physics::TriggerStatus_Enter);

    Physics::ActorContext::SetPositionOrientation(leaverActor, Math::vec3(40.0f, 5.0f, 0.0f), noRotation);
    Physics::state.Step(step, sceneIndex);
    VERIFY(scene.triggerEventBuffer.Size() == 0);

    // A scene query does not use the simulation filter, so a trigger shape is reported by an overlap like
    // any other shape
    Physics::OverlapHit hits[16];
    Physics::QueryFilter filter;

    uint32_t const count = Physics::OverlapSphere(sceneIndex, Math::point(0.0f, 0.5f, 0.0f), 0.5f, hits, 16, filter);
    VERIFY(HitsName(hits, count, volume.id));

    // The mask is read by the query filter as well, so a query from a group the volume does not accept
    // does not find it
    filter.group = 1;
    uint32_t const rejectedCount = Physics::OverlapSphere(sceneIndex, Math::point(20.0f, 0.5f, 0.0f), 0.5f, hits, 16, filter);
    VERIFY(!HitsName(hits, rejectedCount, maskedVolume.id));

    filter.group = 8;
    uint32_t const acceptedCount = Physics::OverlapSphere(sceneIndex, Math::point(20.0f, 0.5f, 0.0f), 0.5f, hits, 16, filter);
    VERIFY(HitsName(hits, acceptedCount, maskedVolume.id));

    // A query that cannot hold the hits answers with the number it wrote, not the number there were
    Physics::OverlapHit one[1];
    uint32_t const clipped = Physics::OverlapSphere(sceneIndex, Math::point(0.0f, 0.5f, 0.0f), 2.0f, one, 1, filter);
    VERIFY(clipped <= 1);

    Physics::DestroyScene(sceneIndex);
    Physics::state.Shutdown();
}

} // namespace Test
//------------------------------------------------------------------------------
