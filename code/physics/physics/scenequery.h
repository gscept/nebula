#pragma once
//------------------------------------------------------------------------------
/**
    Scene queries against a physics scene.

    PhysX only allows scene queries while the scene is not simulating, so these run outside
    the step of the physics frame event.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "core/types.h"
#include "physicsinterface.h"

namespace Physics
{

//------------------------------------------------------------------------------
/**
*/
struct QueryFilter
{
    uint32_t group = 0;
    uint32_t mask = 0xFFFFFFFF;
    Physics::ActorId excludeActorId;
};

//------------------------------------------------------------------------------
/**
    A raycast hit.

    @note The field order is the layout the C# mirror is generated from, so both sides have to be synced.
    The order puts the 16 byte math values after the four byte ones, which is what makes the padding the
    same on both sides.
*/
struct RaycastHit
{
    uint64_t entity; // game entity id
    uint32_t shapeId;
    float distance;
    Math::vec3 point;
    Math::vec3 normal;
    uint32_t faceIndex;
};

//------------------------------------------------------------------------------
/**
    A shape cast hit.

    @note The field order is the layout the C# mirror is generated from, so both sides have to be synced.
    This is the same order as Physics::RaycastHit, which is what keeps the two mirrors the same size.

    @note Distance is the distance the query shape travelled, measured from its pose origin rather than
    from its surface, so a shape reports a hit before its surface reaches the target. A radius 1 sphere
    whose center is 5 from a surface reports distance 4. The point is the contact point, which is a
    different number. A shape that already overlaps geometry at the start reports distance 0, and its
    normal is the reverse of the direction the cast was travelling in, which is the convention PhysX uses
    for an initial overlap.

    @note The distance is what PhysX computed, not an exact geometric distance. A box against a box uses a
    small edge tolerance, so a box cast is a few thousandths short.
*/
struct ShapeCastHit
{
    uint64_t entity; // game entity id
    uint32_t shapeId;
    float distance;
    Math::vec3 point;
    Math::vec3 normal;
    uint32_t faceIndex;
};

//------------------------------------------------------------------------------
/**
    A shape an overlap query found.

    @note The field order is the layout the C# mirror is generated from, so both sides have to be synced.
*/
struct OverlapHit
{
    uint64_t entity; // game entity id
    uint32_t shapeId;
};

//------------------------------------------------------------------------------
/**
    A shape a query sweeps through the scene. Only the parameters matching the type are read.

    @note This is not a collider. It has no material, no resource and no entity, and it is not in the
    shape pool, so a hit names the shape of the body it touched and never the shape that was cast.

    @note Only the position and the orientation of the transform are used. A query shape has no scale.
*/
struct QueryShape
{
    Physics::ColliderType type = Physics::ColliderType_Sphere;
    /// world pose of the shape at the start of the cast
    Math::transform transform;
    Math::vec3 boxExtents = Math::vec3(0.5f, 0.5f, 0.5f);   // half extents
    float sphereRadius = 0.5f;
};

/// Closest hit along a ray. The direction has to be normalized. False when nothing was hit
bool Raycast(IndexT scene, const Math::point& origin, const Math::vector& direction, float maxDistance, Physics::RaycastHit& out, const Physics::QueryFilter& filter);

/// Closest hit along a segment. The direction is the segment itself.
bool SegmentCast(IndexT scene, const Math::point& from, const Math::point& to, Physics::RaycastHit& out, const Physics::QueryFilter& filter);

/// Closest hit along a swept shape. The direction has to be normalized. False when nothing was hit
bool ShapeCast(IndexT scene, const Physics::QueryShape& shape, const Math::vector& direction, float maxDistance, Physics::ShapeCastHit& out, const Physics::QueryFilter& filter);

/// First hit found along a swept shape, which is not necessarily the closest. This is the fast path for
/// a caller that only needs to know that something is in the way. The direction has to be normalized
bool ShapeCastAny(IndexT scene, const Physics::QueryShape& shape, const Math::vector& direction, float maxDistance, Physics::ShapeCastHit& out, const Physics::QueryFilter& filter);

/// Closest hit along a swept sphere
bool SphereCast(IndexT scene, const Math::point& center, float radius, const Math::vector& direction, float maxDistance, Physics::ShapeCastHit& out, const Physics::QueryFilter& filter);

/// First hit found along a swept sphere. See Physics::ShapeCastAny
bool SphereCastAny(IndexT scene, const Math::point& center, float radius, const Math::vector& direction, float maxDistance, Physics::ShapeCastHit& out, const Physics::QueryFilter& filter);

/// Closest hit along a swept box. The pose is the box at the start of the cast
bool BoxCast(IndexT scene, const Math::transform& pose, const Math::vec3& halfExtents, const Math::vector& direction, float maxDistance, Physics::ShapeCastHit& out, const Physics::QueryFilter& filter);

/// First hit found along a swept box. See Physics::ShapeCastAny
bool BoxCastAny(IndexT scene, const Math::transform& pose, const Math::vec3& halfExtents, const Math::vector& direction, float maxDistance, Physics::ShapeCastHit& out, const Physics::QueryFilter& filter);

/// Shapes that overlap a query shape, written to the caller's buffer. Returns the number written.
uint32_t OverlapShape(IndexT scene, const Physics::QueryShape& shape, Physics::OverlapHit* out, uint32_t maxCount, const Physics::QueryFilter& filter);

/// Shapes that overlap a sphere. See Physics::OverlapShape
uint32_t OverlapSphere(IndexT scene, const Math::point& center, float radius, Physics::OverlapHit* out, uint32_t maxCount, const Physics::QueryFilter& filter);

/// Shapes that overlap a box. The pose is the box itself
uint32_t OverlapBox(IndexT scene, const Math::transform& pose, const Math::vec3& halfExtents, Physics::OverlapHit* out, uint32_t maxCount, const Physics::QueryFilter& filter);

} // namespace Physics
