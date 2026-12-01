//------------------------------------------------------------------------------
//  @file scenequerytest.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "stdneb.h"
#include "testbase/testcase.h"
#include "scenequerytest.h"

#include "physicsinterface.h"
#include "physics/physxstate.h"
#include "physics/actorcontext.h"
#include "physics/charactercontext.h"
#include "physics/scenequery.h"

#include "PxPhysicsAPI.h"

using namespace physx;

namespace Test
{
__ImplementClass(Test::SceneQueryTest, 'SQTC', Test::TestCase);

//------------------------------------------------------------------------------
/**
*/
void
SceneQueryTest::Run()
{
    Physics::state.Setup();

    // the fallback material is created by Physics::Setup(), which needs the resource server,
    // so it is created here instead
    Physics::state.FallbackMaterial.material = Physics::state.physics->createMaterial(0.7f, 0.7f, 0.3f);
    Physics::state.FallbackMaterial.density = 1.0f;

    IndexT scene = Physics::CreateScene();

    // A static box with unit extents at y 5, so its top face is at y 6. The actor names the entity
    // its userData holds, and the shape names the id this context allocated for it
    Physics::BodyDescription body;
    body.type = Physics::Static;
    body.scene = scene;
    body.transform = Math::transform(Math::vec3(0.0f, 5.0f, 0.0f));
    body.userData = 1234;

    Physics::ActorId actor = Physics::ActorContext::CreateActor(body);
    VERIFY(Physics::ActorContext::IsValid(actor));

    Physics::ColliderDescription collider;
    collider.type = Physics::ColliderType_Box;
    collider.boxExtents = Math::vec3(1.0f, 1.0f, 1.0f);

    Physics::ShapeId shape = Physics::ActorContext::AddShape(actor, collider);
    VERIFY(Physics::ActorContext::IsValidShape(shape));

    // A query reads the query filter data, which is the same words the simulation filter reads. A shape
    // with the default group has zero filter data, which is why the query filter in physics/scenequery.cc
    // does not rely on PhysX's own data filter
    PxShape* pxShape = Physics::ActorContext::GetShape(shape).shape;
    VERIFY(pxShape != nullptr);
    if (pxShape != nullptr)
        VERIFY(pxShape->getQueryFilterData().word0 == 0);

    Physics::RaycastHit hit;
    Physics::QueryFilter filter;

    // Straight down from y 10. The top face is 4 away
    VERIFY(Physics::Raycast(scene, Math::point(0.0f, 10.0f, 0.0f), Math::vector(0.0f, -1.0f, 0.0f), 6.0f, hit, filter));
    VERIFY(hit.entity == 1234);
    VERIFY(hit.shapeId == shape.id);
    VERIFY(Math::nearequal(hit.distance, 4.0f, 0.0001f));
    VERIFY(Math::nearequal(hit.point.y, 6.0f, 0.0001f));
    // PhysX reports the surface normal pointing out of the shape, so a ray hitting the top face from
    // above gets the up normal rather than the ray's own direction
    VERIFY(Math::nearequal(hit.normal.y, 1.0f, 0.0001f));

    // A ray that stops before it reaches the shape
    VERIFY(!Physics::Raycast(scene, Math::point(0.0f, 10.0f, 0.0f), Math::vector(0.0f, -1.0f, 0.0f), 3.0f, hit, filter));

    // A ray with no length answers false rather than reporting a hit at the origin
    VERIFY(!Physics::Raycast(scene, Math::point(0.0f, 10.0f, 0.0f), Math::vector(0.0f, -1.0f, 0.0f), 0.0f, hit, filter));

    // The segment is the direction and the distance, so two points do not have to be normalized first
    VERIFY(Physics::SegmentCast(scene, Math::point(0.0f, 10.0f, 0.0f), Math::point(0.0f, 5.0f, 0.0f), hit, filter));
    VERIFY(Math::nearequal(hit.distance, 4.0f, 0.0001f));
    VERIFY(hit.shapeId == shape.id);

    // A segment with no length
    VERIFY(!Physics::SegmentCast(scene, Math::point(0.0f, 10.0f, 0.0f), Math::point(0.0f, 10.0f, 0.0f), hit, filter));

    // A second box, far enough from the first that a ray can be aimed at one of them. This is the only
    // shape in the scene with a collision group, which is what a mask is matched against
    Physics::BodyDescription grouped;
    grouped.type = Physics::Static;
    grouped.scene = scene;
    grouped.collisionGroup = 8;
    grouped.transform = Math::transform(Math::vec3(0.0f, 5.0f, 20.0f));
    grouped.userData = 4321;

    Physics::ActorId groupedActor = Physics::ActorContext::CreateActor(grouped);
    VERIFY(Physics::ActorContext::IsValid(groupedActor));

    Physics::ColliderDescription groupedCollider;
    groupedCollider.type = Physics::ColliderType_Box;
    groupedCollider.boxExtents = Math::vec3(1.0f, 1.0f, 1.0f);

    Physics::ShapeId groupedShape = Physics::ActorContext::AddShape(groupedActor, groupedCollider);
    VERIFY(Physics::ActorContext::IsValidShape(groupedShape));

    PxShape* groupedPxShape = Physics::ActorContext::GetShape(groupedShape).shape;
    VERIFY(groupedPxShape != nullptr);
    if (groupedPxShape != nullptr)
        VERIFY(groupedPxShape->getQueryFilterData().word0 == 8);

    Math::point origin(0.0f, 10.0f, 20.0f);
    Math::vector down(0.0f, -1.0f, 0.0f);

    // A query with no group accepts everything, including a shape that has one
    VERIFY(Physics::Raycast(scene, origin, down, 6.0f, hit, filter));
    VERIFY(hit.entity == 4321);

    // A mask that does not include the shape's group rejects it. The default group 0 is accepted by every
    // query, so the query has to come from a group of its own for the mask to be read at all
    filter.group = 1;
    filter.mask = 16;
    VERIFY(!Physics::Raycast(scene, origin, down, 6.0f, hit, filter));

    filter.mask = 8;
    VERIFY(Physics::Raycast(scene, origin, down, 6.0f, hit, filter));
    VERIFY(hit.entity == 4321);

    // The excluded actor is named by its id. A ground check needs this because the ray starts inside the
    // shape the caller owns
    filter.group = 0;
    filter.mask = 0xFFFFFFFF;
    filter.excludeActorId = groupedActor;
    VERIFY(!Physics::Raycast(scene, origin, down, 6.0f, hit, filter));

    filter.excludeActorId = actor;
    VERIFY(Physics::Raycast(scene, origin, down, 6.0f, hit, filter));
    VERIFY(hit.entity == 4321);

    // An id that is not in the pool excludes nothing rather than asserting
    filter.excludeActorId = Physics::ActorId(Ids::InvalidId32);
    VERIFY(Physics::Raycast(scene, origin, down, 6.0f, hit, filter));

    // A query is only allowed while the scene is not simulating, which is the point the physics frame event
    // runs them from. The step here fetches its results before the query
    Physics::state.Step(0.016f, scene);
    VERIFY(Physics::Raycast(scene, origin, down, 6.0f, hit, filter));

    // ------------------------------------------------------------------------------------------
    // Shape casts
    // ------------------------------------------------------------------------------------------

    // Distance is the distance the cast shape travelled, measured from its pose origin rather than from
    // its surface. A radius 1 sphere with its center at y 10 has its surface 4 above the top face of the
    // box, so it travels 3 before the surface touches. The contact point is the number 4 below the origin,
    // which is a different value than the distance
    Physics::QueryShape castShape;
    Physics::ShapeCastHit castHit;

    castShape.type = Physics::ColliderType_Sphere;
    castShape.sphereRadius = 1.0f;
    castShape.transform = Math::transform(Math::vec3(0.0f, 10.0f, 0.0f));

    VERIFY(Physics::ShapeCast(scene, castShape, down, 6.0f, castHit, filter));
    VERIFY(castHit.entity == 1234);
    VERIFY(castHit.shapeId == shape.id);
    VERIFY(Math::nearequal(castHit.distance, 3.0f, 0.0001f));
    VERIFY(Math::nearequal(castHit.point.y, 6.0f, 0.0001f));
    VERIFY(Math::nearequal(castHit.normal.y, 1.0f, 0.0001f));

    // The named wrapper answers with the same hit as the generic one
    VERIFY(Physics::SphereCast(scene, Math::point(0.0f, 10.0f, 0.0f), 1.0f, down, 6.0f, castHit, filter));
    VERIFY(Math::nearequal(castHit.distance, 3.0f, 0.0001f));

    // A cast that stops before its surface reaches the shape
    VERIFY(!Physics::SphereCast(scene, Math::point(0.0f, 10.0f, 0.0f), 1.0f, down, 2.0f, castHit, filter));

    // A shape that already overlaps geometry at the start reports distance 0, and the normal is the reverse
    // of the cast direction rather than a surface normal
    VERIFY(Physics::SphereCast(scene, Math::point(0.0f, 5.0f, 0.0f), 1.0f, down, 6.0f, castHit, filter));
    VERIFY(Math::nearequal(castHit.distance, 0.0f, 0.0001f));
    VERIFY(Math::nearequal(castHit.normal.y, 1.0f, 0.0001f));
    VERIFY(castHit.entity == 1234);

    // A box with unit half extents has its bottom face 1 below its origin, so it travels the same distance
    // as the sphere did. The box does not rotate while it is swept. PhysX uses a small edge tolerance for
    // a box against a box, so these distances are not exact
    castShape.type = Physics::ColliderType_Box;
    castShape.boxExtents = Math::vec3(1.0f, 1.0f, 1.0f);
    castShape.transform = Math::transform(Math::vec3(0.0f, 10.0f, 0.0f));

    VERIFY(Physics::ShapeCast(scene, castShape, down, 6.0f, castHit, filter));
    VERIFY(Math::nearequal(castHit.distance, 3.0f, 0.01f));
    VERIFY(Math::nearequal(castHit.point.y, 6.0f, 0.0001f));

    // The pose decides how far the box travels. The same extents turned 90 degrees around X puts the long
    // axis along Z instead of Y, which leaves 1 rather than 2 between the origin and the bottom face
    castShape.boxExtents = Math::vec3(1.0f, 2.0f, 1.0f);
    VERIFY(Physics::ShapeCast(scene, castShape, down, 6.0f, castHit, filter));
    VERIFY(Math::nearequal(castHit.distance, 2.0f, 0.01f));

    castShape.transform = Math::transform(Math::vec3(0.0f, 10.0f, 0.0f), Math::rotationquataxis(Math::vec3(1.0f, 0.0f, 0.0f), 1.5707963f));
    VERIFY(Physics::ShapeCast(scene, castShape, down, 6.0f, castHit, filter));
    VERIFY(Math::nearequal(castHit.distance, 3.0f, 0.01f));

    // The named wrapper reads the same pose
    VERIFY(Physics::BoxCast(scene, castShape.transform, Math::vec3(1.0f, 2.0f, 1.0f), down, 6.0f, castHit, filter));
    VERIFY(Math::nearequal(castHit.distance, 3.0f, 0.01f));

    // A shape with a zero or negative parameter is not swept, because PhysX asserts on those rather than
    // answering false
    VERIFY(!Physics::SphereCast(scene, Math::point(0.0f, 10.0f, 0.0f), 0.0f, down, 6.0f, castHit, filter));
    VERIFY(!Physics::BoxCast(scene, Math::transform(Math::vec3(0.0f, 10.0f, 0.0f)), Math::vec3(0.0f, 1.0f, 1.0f), down, 6.0f, castHit, filter));

    // A cast with no length
    VERIFY(!Physics::SphereCast(scene, Math::point(0.0f, 10.0f, 0.0f), 1.0f, down, 0.0f, castHit, filter));

    // A type the query shape does not build yet answers false rather than reaching the query
    castShape.type = Physics::ColliderType_Capsule;
    VERIFY(!Physics::ShapeCast(scene, castShape, down, 6.0f, castHit, filter));

    // The filter is read the same way as for a ray
    filter.group = 1;
    filter.mask = 16;
    VERIFY(!Physics::SphereCast(scene, Math::point(0.0f, 10.0f, 20.0f), 1.0f, down, 6.0f, castHit, filter));

    filter.mask = 8;
    VERIFY(Physics::SphereCast(scene, Math::point(0.0f, 10.0f, 20.0f), 1.0f, down, 6.0f, castHit, filter));
    VERIFY(castHit.entity == 4321);

    filter.group = 0;
    filter.mask = 0xFFFFFFFF;
    filter.excludeActorId = groupedActor;
    VERIFY(!Physics::SphereCast(scene, Math::point(0.0f, 10.0f, 20.0f), 1.0f, down, 6.0f, castHit, filter));

    // A third box under the first one, so a cast aimed down can find two shapes. The any hit path reports
    // the first shape the traversal reaches, which is not ordered, so the test accepts either
    Physics::BodyDescription below;
    below.type = Physics::Static;
    below.scene = scene;
    below.transform = Math::transform(Math::vec3(0.0f, 0.0f, 0.0f));
    below.userData = 999;

    Physics::ActorId belowActor = Physics::ActorContext::CreateActor(below);
    VERIFY(Physics::ActorContext::IsValid(belowActor));

    Physics::ColliderDescription belowCollider;
    belowCollider.type = Physics::ColliderType_Box;
    belowCollider.boxExtents = Math::vec3(1.0f, 1.0f, 1.0f);

    Physics::ShapeId belowShape = Physics::ActorContext::AddShape(belowActor, belowCollider);
    VERIFY(Physics::ActorContext::IsValidShape(belowShape));

    VERIFY(Physics::SphereCastAny(scene, Math::point(0.0f, 10.0f, 0.0f), 1.0f, down, 12.0f, castHit, filter));
    VERIFY(castHit.entity == 1234 || castHit.entity == 999);

    // The closest hit path is ordered, so it always names the box at y 5
    VERIFY(Physics::SphereCast(scene, Math::point(0.0f, 10.0f, 0.0f), 1.0f, down, 12.0f, castHit, filter));
    VERIFY(castHit.entity == 1234);

    // A character is in the query through the record this context holds for its controller, which is what
    // lets a hit name the entity the controller belongs to. The shape the controller builds is 0.18 smaller
    // than the box the create info describes, so the distance is not checked here. See ISSUES.md
    Physics::CharacterCreateInfo info;
    info.type = Physics::ColliderType_Box;
    info.box.halfExtents.x = 0.5f;
    info.box.halfExtents.y = 0.9f;
    info.box.halfExtents.z = 0.5f;
    info.collisionGroup = 8;
    info.userData = 0x1234;

    Physics::CharacterId character = Physics::CharacterContext::CreateCharacter(Math::vec3(0.0f, 1.5f, 40.0f), info, scene);
    VERIFY(Physics::CharacterContext::IsValid(character));

    filter.group = 1;
    filter.mask = 8;
    VERIFY(Physics::SphereCast(scene, Math::point(0.0f, 10.0f, 40.0f), 1.0f, down, 8.0f, castHit, filter));
    VERIFY(castHit.entity == 0x1234);
    VERIFY(castHit.shapeId == Physics::CharacterContext::GetCharacter(character).shape.id);
    VERIFY(castHit.distance > 0.0f);

    // A cast is only allowed while the scene is not simulating, and the step fetches its results first
    Physics::state.Step(0.016f, scene);
    VERIFY(Physics::SphereCast(scene, Math::point(0.0f, 10.0f, 40.0f), 1.0f, down, 8.0f, castHit, filter));

    Physics::CharacterContext::DestroyCharacter(character);
    Physics::ActorContext::RemoveShape(belowShape);
    Physics::ActorContext::DiscardActor(belowActor);
    Physics::ActorContext::RemoveShape(groupedShape);
    Physics::ActorContext::DiscardActor(groupedActor);
    Physics::ActorContext::RemoveShape(shape);
    Physics::ActorContext::DiscardActor(actor);
    VERIFY(!Physics::ActorContext::IsValid(actor));

    Physics::DestroyScene(scene);
    Physics::state.Shutdown();
}

} // namespace Test
//------------------------------------------------------------------------------
