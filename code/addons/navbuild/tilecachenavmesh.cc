//------------------------------------------------------------------------------
//  @file tilecachenavmesh.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "navbuild/tilecachenavmesh.h"
#include "DetourAlloc.h"
#include "DetourNavMeshBuilder.h"
#include "zlib/zlib.h"

namespace Navigation
{
namespace Build
{

//------------------------------------------------------------------------------
/**
*/
int
ZlibTileCacheCompressor::maxCompressedSize(const int bufferSize)
{
    return (int)compressBound((uLong)bufferSize);
}

//------------------------------------------------------------------------------
/**
*/
dtStatus
ZlibTileCacheCompressor::compress(const unsigned char* buffer, const int bufferSize, unsigned char* compressed, const int maxCompressedSize, int* compressedSize)
{
    uLongf size = (uLongf)maxCompressedSize;
    if (compress2(compressed, &size, buffer, (uLong)bufferSize, Z_BEST_SPEED) != Z_OK)
    {
        return DT_FAILURE;
    }
    *compressedSize = (int)size;
    return DT_SUCCESS;
}

//------------------------------------------------------------------------------
/**
*/
dtStatus
ZlibTileCacheCompressor::decompress(const unsigned char* compressed, const int compressedSize, unsigned char* buffer, const int maxBufferSize, int* bufferSize)
{
    uLongf size = (uLongf)maxBufferSize;
    if (uncompress(buffer, &size, compressed, (uLong)compressedSize) != Z_OK)
    {
        return DT_FAILURE;
    }
    *bufferSize = (int)size;
    return DT_SUCCESS;
}

//------------------------------------------------------------------------------
/**
*/
void
TileCacheNavMesh::MeshProcess::process(struct dtNavMeshCreateParams* params, unsigned char* polyAreas, unsigned short* polyFlags)
{
    for (int i = 0; i < params->polyCount; i++)
    {
        polyFlags[i] = this->areaFlags[polyAreas[i] & DT_TILECACHE_WALKABLE_AREA];
    }
}

//------------------------------------------------------------------------------
/**
*/
TileCacheNavMesh::TileCacheNavMesh() :
    navMesh(nullptr),
    tileCache(nullptr),
    agentRadius(0.0f),
    upToDate(true),
    batchRequests(0),
    waitingTiles(0)
{
    memset(this->meshProcess.areaFlags, 0, sizeof(this->meshProcess.areaFlags));
}

//------------------------------------------------------------------------------
/**
*/
TileCacheNavMesh::~TileCacheNavMesh()
{
    dtFreeTileCache(this->tileCache);
    dtFreeNavMesh(this->navMesh);
}

//------------------------------------------------------------------------------
/**
*/
bool
TileCacheNavMesh::Setup(const dtNavMeshParams& meshParams, const dtTileCacheParams& cacheParams, const unsigned short* areaFlags, const Util::Array<TileCacheLayer>& layers)
{
    n_assert(this->navMesh == nullptr && this->tileCache == nullptr);
    memcpy(this->meshProcess.areaFlags, areaFlags, sizeof(this->meshProcess.areaFlags));
    this->agentRadius = cacheParams.walkableRadius;

    this->tileCache = dtAllocTileCache();
    this->navMesh = dtAllocNavMesh();
    if (this->tileCache == nullptr || this->navMesh == nullptr)
    {
        return false;
    }
    if (dtStatusFailed(this->tileCache->init(&cacheParams, &this->alloc, &this->compressor, &this->meshProcess)))
    {
        n_warning("TileCacheNavMesh: the tile cache parameters are invalid\n");
        return false;
    }
    if (dtStatusFailed(this->navMesh->init(&meshParams)))
    {
        n_warning("TileCacheNavMesh: the navmesh parameters are invalid\n");
        return false;
    }

    Util::Array<dtCompressedTileRef> refs;
    refs.Reserve(layers.Size());
    for (const TileCacheLayer& layer : layers)
    {
        if (layer.data == nullptr || layer.size <= 0)
        {
            continue;
        }
        // the tile cache frees the data with the tile, a mapped file can't be used
        unsigned char* data = (unsigned char*)dtAlloc(layer.size, DT_ALLOC_PERM);
        memcpy(data, layer.data, layer.size);
        dtCompressedTileRef ref = 0;
        if (dtStatusFailed(this->tileCache->addTile(data, layer.size, DT_COMPRESSEDTILE_FREE_DATA, &ref)))
        {
            n_warning("TileCacheNavMesh: a layer could not be added, the tile cache is full or the layer is invalid\n");
            dtFree(data);
            return false;
        }
        refs.Append(ref);
    }
    for (dtCompressedTileRef ref : refs)
    {
        if (dtStatusFailed(this->tileCache->buildNavMeshTile(ref, this->navMesh)))
        {
            n_warning("TileCacheNavMesh: a tile could not be built\n");
            return false;
        }
    }
    this->upToDate = true;
    return true;
}

//------------------------------------------------------------------------------
/**
*/
TileCacheNavMesh::ObstacleId
TileCacheNavMesh::AddCylinder(const Math::vec3& base, float radius, float height)
{
    n_assert(this->tileCache != nullptr);
    // the baked surface keeps the agent radius away from walls, an obstacle has to as well
    const float pos[3] = { base.x, base.y, base.z };
    const float r = radius + this->agentRadius;
    const float bmin[3] = { base.x - r, base.y, base.z - r };
    const float bmax[3] = { base.x + r, base.y + height, base.z + r };
    if (!this->FitsTouchedTiles(bmin, bmax))
    {
        return 0;
    }
    dtCompressedTileRef tiles[DT_MAX_TOUCHED_TILES];
    const int count = this->TouchedTiles(bmin, bmax, tiles);
    this->MakeRoom(tiles, count);
    dtObstacleRef ref = 0;
    if (dtStatusFailed(this->tileCache->addObstacle(pos, r, height, &ref)))
    {
        n_warning("TileCacheNavMesh: the obstacle could not be added, too many obstacles or requests since the last update\n");
        return 0;
    }
    this->Queue(tiles, count);
    this->upToDate = false;
    return ref;
}

//------------------------------------------------------------------------------
/**
*/
TileCacheNavMesh::ObstacleId
TileCacheNavMesh::AddBox(const Math::vec3& center, const Math::vec3& halfExtents, float yRadians)
{
    n_assert(this->tileCache != nullptr);
    // the baked surface keeps the agent radius away from walls, an obstacle has to as well
    float h[3] = { halfExtents.x + this->agentRadius, halfExtents.y, halfExtents.z + this->agentRadius };

    // Detour bounds a turned box by a square around its longer side, a box turned by a multiple
    // of 90 degrees is axis aligned and its own bounds are much tighter
    const float quarters = yRadians / (N_PI * 0.5f);
    const float nearest = Math::round(quarters);
    const bool axisAligned = Math::abs(quarters - nearest) < 1e-4f;
    if (axisAligned && (int(nearest) & 1) != 0)
    {
        std::swap(h[0], h[2]);
    }

    float bmin[3], bmax[3];
    if (axisAligned)
    {
        bmin[0] = center.x - h[0]; bmin[1] = center.y - h[1]; bmin[2] = center.z - h[2];
        bmax[0] = center.x + h[0]; bmax[1] = center.y + h[1]; bmax[2] = center.z + h[2];
    }
    else
    {
        // the same bounds dtTileCache::getObstacleBounds gives
        const float r = 1.41f * Math::max(h[0], h[2]);
        bmin[0] = center.x - r; bmin[1] = center.y - h[1]; bmin[2] = center.z - r;
        bmax[0] = center.x + r; bmax[1] = center.y + h[1]; bmax[2] = center.z + r;
    }
    if (!this->FitsTouchedTiles(bmin, bmax))
    {
        return 0;
    }
    dtCompressedTileRef tiles[DT_MAX_TOUCHED_TILES];
    const int count = this->TouchedTiles(bmin, bmax, tiles);
    this->MakeRoom(tiles, count);

    dtObstacleRef ref = 0;
    dtStatus status;
    if (axisAligned)
    {
        status = this->tileCache->addBoxObstacle(bmin, bmax, &ref);
    }
    else
    {
        const float c[3] = { center.x, center.y, center.z };
        status = this->tileCache->addBoxObstacle(c, h, yRadians, &ref);
    }
    if (dtStatusFailed(status))
    {
        n_warning("TileCacheNavMesh: the obstacle could not be added, too many obstacles or requests since the last update\n");
        return 0;
    }
    this->Queue(tiles, count);
    this->upToDate = false;
    return ref;
}

//------------------------------------------------------------------------------
/**
    An obstacle remembers at most DT_MAX_TOUCHED_TILES tile layers and leaves the others
    untouched, so a bigger one would only cut part of the navmesh
*/
bool
TileCacheNavMesh::FitsTouchedTiles(const float* bmin, const float* bmax) const
{
    dtCompressedTileRef tiles[DT_MAX_TOUCHED_TILES + 1];
    int count = 0;
    this->tileCache->queryTiles(bmin, bmax, tiles, &count, DT_MAX_TOUCHED_TILES + 1);
    if (count > DT_MAX_TOUCHED_TILES)
    {
        n_warning("TileCacheNavMesh: the obstacle covers more than %d tile layers, split it into smaller ones\n", DT_MAX_TOUCHED_TILES);
        return false;
    }
    return true;
}

//------------------------------------------------------------------------------
/**
*/
bool
TileCacheNavMesh::Remove(ObstacleId obstacle)
{
    n_assert(this->tileCache != nullptr);
    // a ref to a free slot whose salt still matches is found as well, its state tells
    const dtTileCacheObstacle* existing = obstacle != 0 ? this->tileCache->getObstacleByRef(obstacle) : nullptr;
    if (existing == nullptr || existing->state == DT_OBSTACLE_EMPTY || existing->state == DT_OBSTACLE_REMOVING)
    {
        return false;
    }
    float bmin[3], bmax[3];
    this->tileCache->getObstacleBounds(existing, bmin, bmax);
    dtCompressedTileRef tiles[DT_MAX_TOUCHED_TILES];
    const int count = this->TouchedTiles(bmin, bmax, tiles);
    this->MakeRoom(tiles, count);
    if (dtStatusFailed(this->tileCache->removeObstacle(obstacle)))
    {
        n_warning("TileCacheNavMesh: the obstacle could not be removed, too many requests since the last update\n");
        return false;
    }
    this->Queue(tiles, count);
    this->upToDate = false;
    return true;
}

//------------------------------------------------------------------------------
/**
    Detour builds one tile per update, so it is called until the navmesh is up to date or
    maxTiles were built
*/
bool
TileCacheNavMesh::Update(float dt, int maxTiles)
{
    n_assert(this->tileCache != nullptr);
    if (this->upToDate)
    {
        return true;
    }
    for (int i = 0; i < Math::max(maxTiles, 1); i++)
    {
        if (this->Step(dt))
        {
            break;
        }
    }
    return this->upToDate;
}

//------------------------------------------------------------------------------
/**
    Mirrors dtTileCache::update: with no tile waiting it takes the queued requests as a new
    batch, then it rebuilds one tile
*/
bool
TileCacheNavMesh::Step(float dt)
{
    if (this->waitingTiles == 0)
    {
        this->waitingTiles = this->batch.Size();
        this->batch.Clear();
        this->batchRequests = 0;
    }
    if (this->waitingTiles > 0)
    {
        this->waitingTiles--;
    }
    bool done = false;
    if (dtStatusFailed(this->tileCache->update(dt, this->navMesh, &done)))
    {
        n_warning("TileCacheNavMesh: a tile could not be rebuilt\n");
    }
    if (done)
    {
        this->batch.Clear();
        this->batchRequests = 0;
        this->waitingTiles = 0;
        this->upToDate = true;
    }
    return done;
}

//------------------------------------------------------------------------------
/**
*/
void
TileCacheNavMesh::Flush()
{
    // every step rebuilds a tile, the waiting ones and one batch are at most 2 * MaxBatchTiles
    for (int i = 0; i < 4 * MaxBatchTiles && !this->upToDate; i++)
    {
        this->Step(0.0f);
    }
    if (!this->upToDate)
    {
        n_warning("TileCacheNavMesh: the tile cache didn't catch up with its requests\n");
    }
}

//------------------------------------------------------------------------------
/**
*/
int
TileCacheNavMesh::TouchedTiles(const float* bmin, const float* bmax, dtCompressedTileRef* tiles) const
{
    int count = 0;
    this->tileCache->queryTiles(bmin, bmax, tiles, &count, DT_MAX_TOUCHED_TILES);
    return count;
}

//------------------------------------------------------------------------------
/**
*/
void
TileCacheNavMesh::MakeRoom(const dtCompressedTileRef* tiles, int count)
{
    int size = this->batch.Size();
    for (int i = 0; i < count; i++)
    {
        if (this->batch.FindIndex(tiles[i]) == InvalidIndex)
        {
            size++;
        }
    }
    if (size > MaxBatchTiles || this->batchRequests >= MaxRequests)
    {
        this->Flush();
    }
}

//------------------------------------------------------------------------------
/**
*/
void
TileCacheNavMesh::Queue(const dtCompressedTileRef* tiles, int count)
{
    for (int i = 0; i < count; i++)
    {
        if (this->batch.FindIndex(tiles[i]) == InvalidIndex)
        {
            this->batch.Append(tiles[i]);
        }
    }
    this->batchRequests++;
}

} // namespace Build
} // namespace Navigation
