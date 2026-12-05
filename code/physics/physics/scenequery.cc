//------------------------------------------------------------------------------
//  @file scenequery.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "PxConfig.h"
#include "physics/scenequery.h"
#include "physics/physxstate.h"
#include "physics/actorcontext.h"
#include "physics/utils.h"

using namespace physx;

namespace Physics
{

namespace
{

//------------------------------------------------------------------------------
/**
    The query's own filter data is left empty on purpose. PhysX skips a shape when the bitwise
    AND value of the query data and the shape's query filter data is zero, and the AND is done per
    word, so a group mask put in word0 would skip every shape with the default group 0, which are
    exactly the shapes that are meant to match everything. The group, the mask and the excluded
    actor are carried on the callback instead, and the query runs with ePREFILTER so the
    callback is what decides.
*/
class QueryFilterCallback : public PxQueryFilterCallback
{
public:
    uint32_t group;
    uint32_t mask;
    uint32_t excludeActorId;

    /// What a shape that passes is reported as. An overlap query cannot take eBLOCK, so those queries
    /// set this to eTOUCH
    PxQueryHitType::Enum hitType;

    QueryFilterCallback() : group(0), mask(0xFFFFFFFF), excludeActorId(Ids::InvalidId32), hitType(PxQueryHitType::eBLOCK)
    {}

    PxQueryHitType::Enum preFilter(const PxFilterData& filterData, const PxShape* shape, const PxRigidActor* actor, PxHitFlags& queryFlags) override
    {
        // What the actor carries is the id this context allocated for it, which is the same thing the
        // filter names, so the comparison is against the id rather than the entity the actor belongs to.
        // A character controller shape has no actor, so the guard has to come before the read
        if (actor == nullptr)
            return this->hitType;

        if (this->excludeActorId != Ids::InvalidId32 && actor->userData == (void*)(uintptr_t)this->excludeActorId)
            return PxQueryHitType::eNONE;

        // word0 is the collision group the body carries, which is what the shape's filter data holds
        uint32_t const shapeGroup = shape->getQueryFilterData().word0;
        if (shapeGroup != 0 && this->group != 0 && (shapeGroup & this->mask) == 0)
            return PxQueryHitType::eNONE;

        // word2 is the set of groups a trigger shape accepts
        if (shape->getFlags() & PxShapeFlag::eTRIGGER_SHAPE)
        {
            uint32_t const shapeMask = shape->getQueryFilterData().word2;
            if (this->group != 0 && (this->group & shapeMask) == 0)
                return PxQueryHitType::eNONE;
        }

        return this->hitType;
    }

    PxQueryHitType::Enum postFilter(const PxFilterData& filterData, const PxQueryHit& hit, const PxShape* shape, const PxRigidActor* actor) override
    {
        return this->hitType;
    }
};

//------------------------------------------------------------------------------
/**
*/
static void
FillHit(Physics::RaycastHit& out, const PxRaycastHit& hit)
{
    out.point.x = hit.position.x;
    out.point.y = hit.position.y;
    out.point.z = hit.position.z;

    out.normal.x = hit.normal.x;
    out.normal.y = hit.normal.y;
    out.normal.z = hit.normal.z;

    out.distance = hit.distance;
    out.faceIndex = hit.faceIndex;

    out.shapeId = 0xFFFFFFFF;
    out.entity = 0;

    if (hit.shape != nullptr)
    {
        ShapeId const shapeId((uint32_t)(uintptr_t)hit.shape->userData);
        if (ActorContext::IsValidShape(shapeId))
            out.shapeId = shapeId.id;
    }

    if (hit.actor != nullptr)
    {
        ActorId const actorId((uint32_t)(uintptr_t)hit.actor->userData);
        if (ActorContext::IsValid(actorId))
            out.entity = ActorContext::GetActor(actorId).userData;
    }
}

//------------------------------------------------------------------------------
/**
    Fill a shape cast hit from a PhysX sweep hit. The shape and the actor carry the same ids a raycast
    hit reads, so the entity and the shape id are resolved the same way.

    @note PhysX only writes the position and the normal when the hit flags ask for them, and the query
    runs with eDEFAULT, which asks for both. A sweep that started inside geometry reports distance 0,
    and its normal is the reverse of the sweep direction, which is the convention PhysX uses for an
    initial overlap.
*/
static void
FillShapeCastHit(Physics::ShapeCastHit& out, const PxSweepHit& hit)
{
    out.point.x = hit.position.x;
    out.point.y = hit.position.y;
    out.point.z = hit.position.z;

    out.normal.x = hit.normal.x;
    out.normal.y = hit.normal.y;
    out.normal.z = hit.normal.z;

    out.distance = hit.distance;
    out.faceIndex = hit.faceIndex;

    out.shapeId = 0xFFFFFFFF;
    out.entity = 0;

    if (hit.shape != nullptr)
    {
        ShapeId const shapeId((uint32_t)(uintptr_t)hit.shape->userData);
        if (ActorContext::IsValidShape(shapeId))
            out.shapeId = shapeId.id;
    }

    if (hit.actor != nullptr)
    {
        ActorId const actorId((uint32_t)(uintptr_t)hit.actor->userData);
        if (ActorContext::IsValid(actorId))
            out.entity = ActorContext::GetActor(actorId).userData;
    }
}

//------------------------------------------------------------------------------
/**
*/
static void
FillOverlapHit(Physics::OverlapHit& out, const PxOverlapHit& hit)
{
    out.shapeId = 0xFFFFFFFF;
    out.entity = 0;

    if (hit.shape != nullptr)
    {
        ShapeId const shapeId((uint32_t)(uintptr_t)hit.shape->userData);
        if (ActorContext::IsValidShape(shapeId))
            out.shapeId = shapeId.id;
    }

    if (hit.actor != nullptr)
    {
        ActorId const actorId((uint32_t)(uintptr_t)hit.actor->userData);
        if (ActorContext::IsValid(actorId))
            out.entity = ActorContext::GetActor(actorId).userData;
    }
}

//------------------------------------------------------------------------------
/**
*/
class OverlapWriter : public PxHitCallback<PxOverlapHit>
{
public:
    Physics::OverlapHit* out;
    uint32_t maxCount;
    uint32_t count;

    OverlapWriter(Physics::OverlapHit* outBuffer, uint32_t outMax, PxOverlapHit* buffer, uint32_t bufferSize)
        : PxHitCallback<PxOverlapHit>(buffer, bufferSize), out(outBuffer), maxCount(outMax), count(0)
    {}

    PxAgain processTouches(const PxOverlapHit* buffer, PxU32 nbHits) override
    {
        for (PxU32 i = 0; i < nbHits; i++)
        {
            if (this->count >= this->maxCount)
                return false;

            FillOverlapHit(this->out[this->count], buffer[i]);
            this->count++;
        }
        return true;
    }
};

//------------------------------------------------------------------------------
/**
*/
static uint32_t
QueryOverlap(IndexT scene, const Physics::QueryShape& shape, Physics::OverlapHit* out, uint32_t maxCount, const Physics::QueryFilter& filter)
{
    if (out == nullptr || maxCount == 0)
        return 0;

    Physics::Scene& s = Physics::GetScene(scene);
    if (s.scene == nullptr)
        return 0;

    // PhysX asserts on a geometry with a zero or negative parameter, so an invalid shape answers zero
    // here rather than reaching the query
    PxSphereGeometry sphere;
    PxBoxGeometry box;
    const PxGeometry* geometry = nullptr;

    if (shape.type == Physics::ColliderType_Sphere)
    {
        sphere = PxSphereGeometry(shape.sphereRadius);
        if (!sphere.isValid())
            return 0;
        geometry = &sphere;
    }
    else if (shape.type == Physics::ColliderType_Box)
    {
        box = PxBoxGeometry(shape.boxExtents.x, shape.boxExtents.y, shape.boxExtents.z);
        if (!box.isValid())
            return 0;
        geometry = &box;
    }
    else
    {
        // PhysX can overlap a capsule, but the query shape does not carry the parameters for one yet
        return 0;
    }

    QueryFilterCallback callback;
    callback.group = filter.group;
    callback.mask = filter.mask;
    callback.excludeActorId = filter.excludeActorId.id;
    callback.hitType = PxQueryHitType::eTOUCH;

    // PhysX needs a buffer of its own hit type, and the one the module has is 256 entries. A caller
    // with a bigger buffer still cannot get more than that from one query
    uint32_t const bufferSize = maxCount < MAX_SHAPE_OVERLAPS ? maxCount : MAX_SHAPE_OVERLAPS;
    OverlapWriter writer(out, maxCount, state.overlapBuffer, bufferSize);

    PxQueryFilterData filterData;
    filterData.flags = PxQueryFlag::eSTATIC | PxQueryFlag::eDYNAMIC | PxQueryFlag::ePREFILTER | PxQueryFlag::eNO_BLOCK;

    s.scene->overlap(*geometry, Neb2PxTrans(shape.transform), writer, filterData, &callback);
    return writer.count;
}

//------------------------------------------------------------------------------
/**
*/
static bool
QueryRay(IndexT scene, const Math::point& origin, const Math::vector& direction, float maxDistance, Physics::RaycastHit& out, const Physics::QueryFilter& filter)
{
    if (maxDistance <= 0.0f)
        return false;

    Physics::Scene& s = Physics::GetScene(scene);
    if (s.scene == nullptr)
        return false;

    QueryFilterCallback callback;
    callback.group = filter.group;
    callback.mask = filter.mask;
    callback.excludeActorId = filter.excludeActorId.id;

    PxQueryFilterData filterData;
    filterData.flags = PxQueryFlag::eSTATIC | PxQueryFlag::eDYNAMIC | PxQueryFlag::ePREFILTER;

    PxRaycastBuffer buffer;
    if (!s.scene->raycast(Neb2PxPnt(origin), Neb2PxVec(direction), maxDistance, buffer, PxHitFlag::eDEFAULT, filterData, &callback))
        return false;

    if (!buffer.hasBlock)
        return false;

    FillHit(out, buffer.block);
    return true;
}

//------------------------------------------------------------------------------
/**
    Sweep a shape through the scene and report one hit.

    anyHit makes the query stop at the first shape it finds, which is not necessarily the closest.
    With that flag the first hit is still reported through the blocking slot of the buffer, so the
    same fill is used for both.
*/
static bool
QuerySweep(IndexT scene, const Physics::QueryShape& shape, const Math::vector& direction, float maxDistance, Physics::ShapeCastHit& out, const Physics::QueryFilter& filter, bool anyHit)
{
    if (maxDistance <= 0.0f)
        return false;

    Physics::Scene& s = Physics::GetScene(scene);
    if (s.scene == nullptr)
        return false;

    // PhysX asserts on a geometry with a zero or negative parameter, so an invalid shape answers false
    // here rather than reaching the query
    PxSphereGeometry sphere;
    PxBoxGeometry box;
    const PxGeometry* geometry = nullptr;

    if (shape.type == Physics::ColliderType_Sphere)
    {
        sphere = PxSphereGeometry(shape.sphereRadius);
        if (!sphere.isValid())
            return false;
        geometry = &sphere;
    }
    else if (shape.type == Physics::ColliderType_Box)
    {
        box = PxBoxGeometry(shape.boxExtents.x, shape.boxExtents.y, shape.boxExtents.z);
        if (!box.isValid())
            return false;
        geometry = &box;
    }
    else
    {
        // PhysX can sweep a capsule, but the query shape does not carry the parameters for one yet
        return false;
    }

    QueryFilterCallback callback;
    callback.group = filter.group;
    callback.mask = filter.mask;
    callback.excludeActorId = filter.excludeActorId.id;

    PxQueryFilterData filterData;
    filterData.flags = PxQueryFlag::eSTATIC | PxQueryFlag::eDYNAMIC | PxQueryFlag::ePREFILTER;
    if (anyHit)
        filterData.flags |= PxQueryFlag::eANY_HIT;

    // The distance is clamped by PhysX to PX_MAX_SWEEP_DISTANCE, which is large enough that a caller
    // asking for infinity is not a problem
    PxSweepBuffer buffer;
    if (!s.scene->sweep(*geometry, Neb2PxTrans(shape.transform), Neb2PxVec(direction), maxDistance, buffer, PxHitFlag::eDEFAULT, filterData, &callback))
        return false;

    if (!buffer.hasBlock)
        return false;

    FillShapeCastHit(out, buffer.block);
    return true;
}

} // anonymous namespace

//------------------------------------------------------------------------------
/**
*/
bool
Raycast(IndexT scene, const Math::point& origin, const Math::vector& direction, float maxDistance, Physics::RaycastHit& out, const Physics::QueryFilter& filter)
{
    return QueryRay(scene, origin, direction, maxDistance, out, filter);
}

//------------------------------------------------------------------------------
/**
*/
bool
SegmentCast(IndexT scene, const Math::point& from, const Math::point& to, Physics::RaycastHit& out, const Physics::QueryFilter& filter)
{
    Math::vector direction(to.x - from.x, to.y - from.y, to.z - from.z);

    float const length = Math::length(direction);
    if (length <= 0.0f)
        return false;

    return QueryRay(scene, from, Math::normalize(direction), length, out, filter);
}

//------------------------------------------------------------------------------
/**
*/
bool
ShapeCast(IndexT scene, const Physics::QueryShape& shape, const Math::vector& direction, float maxDistance, Physics::ShapeCastHit& out, const Physics::QueryFilter& filter)
{
    return QuerySweep(scene, shape, direction, maxDistance, out, filter, false);
}

//------------------------------------------------------------------------------
/**
*/
bool
ShapeCastAny(IndexT scene, const Physics::QueryShape& shape, const Math::vector& direction, float maxDistance, Physics::ShapeCastHit& out, const Physics::QueryFilter& filter)
{
    return QuerySweep(scene, shape, direction, maxDistance, out, filter, true);
}

//------------------------------------------------------------------------------
/**
*/
bool
SphereCast(IndexT scene, const Math::point& center, float radius, const Math::vector& direction, float maxDistance, Physics::ShapeCastHit& out, const Physics::QueryFilter& filter)
{
    Physics::QueryShape shape;
    shape.type = Physics::ColliderType_Sphere;
    shape.transform.position = Math::vec3(center.x, center.y, center.z);
    shape.sphereRadius = radius;

    return QuerySweep(scene, shape, direction, maxDistance, out, filter, false);
}

//------------------------------------------------------------------------------
/**
*/
bool
SphereCastAny(IndexT scene, const Math::point& center, float radius, const Math::vector& direction, float maxDistance, Physics::ShapeCastHit& out, const Physics::QueryFilter& filter)
{
    Physics::QueryShape shape;
    shape.type = Physics::ColliderType_Sphere;
    shape.transform.position = Math::vec3(center.x, center.y, center.z);
    shape.sphereRadius = radius;

    return QuerySweep(scene, shape, direction, maxDistance, out, filter, true);
}

//------------------------------------------------------------------------------
/**
*/
bool
BoxCast(IndexT scene, const Math::transform& pose, const Math::vec3& halfExtents, const Math::vector& direction, float maxDistance, Physics::ShapeCastHit& out, const Physics::QueryFilter& filter)
{
    Physics::QueryShape shape;
    shape.type = Physics::ColliderType_Box;
    shape.transform = pose;
    shape.boxExtents = halfExtents;

    return QuerySweep(scene, shape, direction, maxDistance, out, filter, false);
}

//------------------------------------------------------------------------------
/**
*/
bool
BoxCastAny(IndexT scene, const Math::transform& pose, const Math::vec3& halfExtents, const Math::vector& direction, float maxDistance, Physics::ShapeCastHit& out, const Physics::QueryFilter& filter)
{
    Physics::QueryShape shape;
    shape.type = Physics::ColliderType_Box;
    shape.transform = pose;
    shape.boxExtents = halfExtents;

    return QuerySweep(scene, shape, direction, maxDistance, out, filter, true);
}

//------------------------------------------------------------------------------
/**
*/
uint32_t
OverlapShape(IndexT scene, const Physics::QueryShape& shape, Physics::OverlapHit* out, uint32_t maxCount, const Physics::QueryFilter& filter)
{
    return QueryOverlap(scene, shape, out, maxCount, filter);
}

//------------------------------------------------------------------------------
/**
*/
uint32_t
OverlapSphere(IndexT scene, const Math::point& center, float radius, Physics::OverlapHit* out, uint32_t maxCount, const Physics::QueryFilter& filter)
{
    Physics::QueryShape shape;
    shape.type = Physics::ColliderType_Sphere;
    shape.transform.position = Math::vec3(center.x, center.y, center.z);
    shape.sphereRadius = radius;

    return QueryOverlap(scene, shape, out, maxCount, filter);
}

//------------------------------------------------------------------------------
/**
*/
uint32_t
OverlapBox(IndexT scene, const Math::transform& pose, const Math::vec3& halfExtents, Physics::OverlapHit* out, uint32_t maxCount, const Physics::QueryFilter& filter)
{
    Physics::QueryShape shape;
    shape.type = Physics::ColliderType_Box;
    shape.transform = pose;
    shape.boxExtents = halfExtents;

    return QueryOverlap(scene, shape, out, maxCount, filter);
}

} // namespace Physics
