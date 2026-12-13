#pragma once
//------------------------------------------------------------------------------
/**
    Queries on a loaded navmesh

    Points are found on the surface of a navmesh, paths follow it from one point to
    another. A navmesh is picked with NavigationFeature::FindNavMesh, by the agent kind
    it was baked for.

    A filter decides which polygons a query may use, and what walking on each area costs.
    The default filter has the costs of the area table and lets every polygon with a flag
    through, a polygon of an area without flags is never used.

    Every navmesh has one Detour query, the functions run on the game thread only.

    Obstacles change a navmesh baked with a tile cache: a cylinder or a box, turned around
    the vertical axis only, is cut out of its surface, kept the agent radius away like the
    walls of the bake. The tiles it touches are rebuilt at the start of a frame, so queries
    and agents see it from then on. Agents whose path ran through it search a new one. A
    navmesh takes up to 64 obstacle changes between two frames, and as many obstacles as
    its work file allows. The obstacles of a navmesh are gone when it is reloaded.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "math/point.h"
#include "math/vec3.h"
#include "util/array.h"
#include "util/string.h"
#include "navbuild/navmeshbuilder.h"
#include "navigationfeature/streamnavmeshcache.h"

namespace NavigationFeature
{

/// an obstacle on a tile cache navmesh, 0 is none
typedef uint32_t ObstacleId;
/// a door on a tile cache navmesh, 0 is none
typedef uint32_t DoorId;

struct QueryFilter
{
    /// cost of walking a unit on each area, by area id
    float areaCost[64];
    /// a polygon is used if it has one of these flags
    uint16_t includeFlags = 0xffff;
    /// and none of these, the polygons of closed doors are left out
    uint16_t excludeFlags = Navigation::Build::PolyFlag_Disabled;
};

enum class PathStatus
{
    /// the path reaches the end
    Found,
    /// the end can't be reached, the path ends at the point closest to it
    Partial,
    /// there is no navmesh surface near the start
    NoStart,
    /// there is no navmesh surface near the end
    NoEnd,
    /// the navmesh isn't loaded, or the search failed
    Failed
};

struct NavPath
{
    PathStatus status = PathStatus::Failed;
    /// the corners of the path on the surface, from the start to the end
    Util::Array<Math::point> points;
    /// the area of each segment, from points[i] to points[i + 1]
    Util::Array<unsigned char> areas;
    /// the length of the path
    float length = 0.0f;
    /// the length of every segment times the cost of its area
    float cost = 0.0f;
    /// how many polygons the path crosses, agents follow at most 256 of them before they plan again
    int polygons = 0;
};

/// a filter with the area costs of the area table, every flag included but the closed doors, those closed to an agent group too if one is given
QueryFilter DefaultQueryFilter(int agentGroup = 0);
/// set the cost of an area by name, false if the area table has no such area
bool SetAreaCost(QueryFilter& filter, const Util::String& area, float cost);

/// half the size of the box points are looked for in, from the agent kind of the navmesh
Math::vec3 SearchExtents(Navigation::NavMeshId navMesh);
/// the point on the surface closest to a position, within the extents around it. Returns false if there is none
bool FindNearestPoint(Navigation::NavMeshId navMesh, const Math::point& position, const Math::vec3& extents, Math::point& outPoint, const QueryFilter* filter = nullptr);
/// a path between two positions, which are moved to the closest surface within the search extents first
NavPath FindPath(Navigation::NavMeshId navMesh, const Math::point& start, const Math::point& end, const QueryFilter* filter = nullptr);
/// walk along the surface from start towards end. Returns true and the point where it is blocked if an edge of the navmesh is in the way
bool Raycast(Navigation::NavMeshId navMesh, const Math::point& start, const Math::point& end, Math::point& outHit, const QueryFilter* filter = nullptr);
/// a random point on the surface, every area of surface is as likely. Returns false if the navmesh has none the filter lets through
bool RandomPoint(Navigation::NavMeshId navMesh, Math::point& outPoint, const QueryFilter* filter = nullptr);
/// true if the navmesh was baked with a tile cache, only those take obstacles
bool HasTileCache(Navigation::NavMeshId navMesh);
/// cut a vertical cylinder standing on base out of the surface. Returns 0 if the navmesh has no tile cache or no room for it
ObstacleId AddCylinderObstacle(Navigation::NavMeshId navMesh, const Math::point& base, float radius, float height);
/// cut a box out of the surface, turned by yRotation radians around the vertical axis. Returns 0 if the navmesh has no tile cache or no room for it
ObstacleId AddBoxObstacle(Navigation::NavMeshId navMesh, const Math::point& center, const Math::vec3& halfExtents, float yRotation);
/// give the surface under an obstacle back. Returns false if there is no such obstacle or no room for the change this frame
bool RemoveObstacle(Navigation::NavMeshId navMesh, ObstacleId obstacle);
/// true when the surface has every obstacle change, false while tiles wait to be rebuilt
bool ObstaclesUpToDate(Navigation::NavMeshId navMesh);
/// a door over the polygons of an area whose centre is in a box turned by yRotation radians around the vertical axis.
/// While it is closed they get the Disabled flag, which the default filter leaves out, without a tile rebuild. The area
/// has to be baked in, so the door's polygons are apart. Returns 0 if the navmesh has no tile cache or there is no such area
/// closedToGroups has bit g-1 for the agent group g (NavAgent::group) the door is closed to, 0 closes it to every agent
DoorId AddDoor(Navigation::NavMeshId navMesh, const Util::String& area, const Math::point& center, const Math::vec3& halfExtents, float yRotation, bool open, unsigned int closedToGroups = 0);
/// open or close a door, false if there is no such door
bool SetDoorOpen(Navigation::NavMeshId navMesh, DoorId door, bool open);
/// remove a door, its polygons are open again
bool RemoveDoor(Navigation::NavMeshId navMesh, DoorId door);

/// a random point on the surface which is connected to the center, on a polygon the circle touches, so it may be up to a polygon outside the radius. Returns false if there is none
bool RandomPointAround(Navigation::NavMeshId navMesh, const Math::point& center, float radius, Math::point& outPoint, const QueryFilter* filter = nullptr);

} // namespace NavigationFeature
