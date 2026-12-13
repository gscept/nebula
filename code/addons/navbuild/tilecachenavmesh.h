#pragma once
//------------------------------------------------------------------------------
/**
    Navigation::Build::TileCacheNavMesh

    A Detour navmesh whose tiles are built from compressed tile cache layers, so that
    obstacles can be added and removed at runtime. Adding or removing one only queues
    a request, the tiles it touches are rebuilt by Update, so the navmesh changes a
    frame or more later. Polygons of rebuilt tiles get new refs, paths through them
    have to be searched again, which a Detour crowd does by itself.

    Obstacles are cut out of the walkable surface widened by the agent radius, like the
    baked surface keeps the radius away from walls, at the resolution of the cells. A box
    only turns around the vertical axis.

    Detour takes the queued requests in one batch and drops, without a word, the tiles past its
    64th that the batch touches, and the obstacles still count as done. So a change that would
    overflow the batch first rebuilds every tile that is waiting, which can take a while for a
    burst of big obstacles but never leaves an obstacle out of the navmesh.

    Doors close a part of the navmesh without rebuilding it: a door is a box, and its polygons
    of one area, the ones whose centre is in the box, get the Disabled flag while it is closed,
    or, for a door closed to some agent groups only, the flags of those groups.
    The area has to be marked when the navmesh is baked, so the door's polygons are apart from
    the ones around them. Opening and closing a door is queued like an obstacle and applied by
    Update; tiles which are rebuilt later get the flags of the doors as they are then.

    The layers are compressed with zlib.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "util/array.h"
#include "math/vec3.h"
#include "DetourNavMesh.h"
#include "DetourTileCache.h"
#include "DetourTileCacheBuilder.h"

namespace Navigation
{
namespace Build
{

/// one compressed tile cache layer, as dtBuildTileCacheLayer produced it
struct TileCacheLayer
{
    const unsigned char* data = nullptr;
    int size = 0;
};

/// compresses tile cache layers with zlib
class ZlibTileCacheCompressor : public dtTileCacheCompressor
{
public:
    int maxCompressedSize(const int bufferSize) override;
    dtStatus compress(const unsigned char* buffer, const int bufferSize, unsigned char* compressed, const int maxCompressedSize, int* compressedSize) override;
    dtStatus decompress(const unsigned char* compressed, const int compressedSize, unsigned char* buffer, const int maxBufferSize, int* bufferSize) override;
};

class TileCacheNavMesh
{
public:
    /// an obstacle, 0 is none
    typedef dtObstacleRef ObstacleId;
    /// a door, 0 is none
    typedef uint32_t DoorId;
    /// obstacle requests a tile cache takes between two updates
    static constexpr int MaxRequests = 64;

    /// constructor
    TileCacheNavMesh();
    /// destructor, frees the navmesh
    ~TileCacheNavMesh();

    /// set up from layers, which are copied, and build every tile
    bool Setup(const dtNavMeshParams& meshParams, const dtTileCacheParams& cacheParams, const unsigned short* areaFlags, const Util::Array<TileCacheLayer>& layers);

    /// the navmesh, its tiles change when obstacles do
    dtNavMesh* GetNavMesh() const;
    /// the tile cache
    dtTileCache* GetTileCache() const;

    /// add a vertical cylinder standing on base, returns 0 if the request queue or the obstacle pool is full or it covers more than DT_MAX_TOUCHED_TILES tile layers
    ObstacleId AddCylinder(const Math::vec3& base, float radius, float height);
    /// add a box, turned by yRadians around the vertical axis, returns 0 if the request queue or the obstacle pool is full or it covers more than DT_MAX_TOUCHED_TILES tile layers
    ObstacleId AddBox(const Math::vec3& center, const Math::vec3& halfExtents, float yRadians);
    /// remove an obstacle, false if it doesn't exist or the request queue is full
    bool Remove(ObstacleId obstacle);
    /// add a door over the polygons of an area whose centre is in a box turned by yRadians around the vertical axis, returns 0 for an invalid area
    /// closedToGroups has bit g-1 for agent group g, 0 closes the door to every agent
    DoorId AddDoor(const Math::vec3& center, const Math::vec3& halfExtents, float yRadians, unsigned char area, bool open, unsigned int closedToGroups = 0);
    /// open or close a door, false if it doesn't exist
    bool SetDoorOpen(DoorId door, bool open);
    /// remove a door, which opens its polygons, false if it doesn't exist
    bool RemoveDoor(DoorId door);

    /// rebuild tiles where obstacles changed, at most maxTiles of them, and apply door changes. Returns true when the navmesh is up to date
    bool Update(float dt, int maxTiles);
    /// true when every obstacle request is in the tiles and every door change is applied
    bool IsUpToDate() const;

private:
    /// false, with a warning, if an obstacle with these bounds covers more tile layers than it can remember
    bool FitsTouchedTiles(const float* bmin, const float* bmax) const;
    /// the tile layers within bounds, at most DT_MAX_TOUCHED_TILES like Detour remembers
    int TouchedTiles(const float* bmin, const float* bmax, dtCompressedTileRef* tiles) const;
    /// rebuild every waiting tile first if a request touching these tiles wouldn't fit in the batch
    void MakeRoom(const dtCompressedTileRef* tiles, int count);
    /// note a queued request touching these tiles
    void Queue(const dtCompressedTileRef* tiles, int count);
    /// one Detour update, keeping track of the batch
    bool Step(float dt);
    /// rebuild until every request is in the tiles
    void Flush();

    struct Door
    {
        DoorId id;
        float center[3];
        float halfExtents[3];
        float cosYaw, sinYaw;
        unsigned char area;
        /// the flags the polygons get while it is closed
        unsigned short closedFlags;
        bool open;
        /// the polygons don't have the flags of open yet
        bool dirty;
        /// removed once its polygons are open
        bool removing;
    };
    /// true if a point is in a door's box
    static bool InDoor(const Door& door, const float* point);
    /// give the polygons of a door in the built tiles the flags of its state, returns how many there are
    int ApplyDoor(const Door& door);
    /// apply the door changes
    void ApplyDoors();

    /// gives the polygons of built tiles the flags of their area, and of the closed doors they are in
    struct MeshProcess : public dtTileCacheMeshProcess
    {
        unsigned short areaFlags[64];
        const Util::Array<Door>* doors = nullptr;
        void process(struct dtNavMeshCreateParams* params, unsigned char* polyAreas, unsigned short* polyFlags) override;
    };

    Util::Array<Door> doors;
    DoorId nextDoor;
    bool doorsDirty;

    dtNavMesh* navMesh;
    dtTileCache* tileCache;
    dtTileCacheAlloc alloc;
    ZlibTileCacheCompressor compressor;
    MeshProcess meshProcess;
    float agentRadius;
    bool upToDate;

    /// the tiles the requests queued since Detour took the last batch touch, and how many requests
    Util::Array<dtCompressedTileRef> batch;
    int batchRequests;
    /// tiles of the batches Detour took and hasn't rebuilt yet, it only takes a new batch when this is 0
    int waitingTiles;
    /// tiles Detour takes in one batch, DT_TILECACHE's MAX_UPDATE
    static constexpr int MaxBatchTiles = 64;
};

//------------------------------------------------------------------------------
/**
*/
inline dtNavMesh*
TileCacheNavMesh::GetNavMesh() const
{
    return this->navMesh;
}

//------------------------------------------------------------------------------
/**
*/
inline dtTileCache*
TileCacheNavMesh::GetTileCache() const
{
    return this->tileCache;
}

//------------------------------------------------------------------------------
/**
*/
inline bool
TileCacheNavMesh::IsUpToDate() const
{
    return this->upToDate && !this->doorsDirty;
}

} // namespace Build
} // namespace Navigation
