#pragma once
//------------------------------------------------------------------------------
/**
    The texture tile cache keeps track of which texture tiles should be used based 
    on a last recently used heuristic

    @copyright
    (C) 2020 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "core/types.h"
#include "math/scalar.h"
namespace Terrain
{


struct IndirectionEntry
{
    uint mip : 4;
    uint physicalOffsetX : 14;
    uint physicalOffsetY : 14;
};
static_assert(alignof(IndirectionEntry) == 4);
static_assert(sizeof(IndirectionEntry) == 4);

struct TileCacheEntry
{
    struct Entry
    {
        uint64_t tiles : 10;                // must hold at least SubTextureMaxTiles from TerrainContext.h
        uint64_t tileX : 11;                // must hold at least SubTextureMaxTiles
        uint64_t tileY : 11;                // same as above
        uint64_t subTextureIndex : 32;      // the index of the subtexture
    };
    union
    {
        Entry entry;
        uint64_t hash;
    };

    bool operator>(const TileCacheEntry& rhs) const
    {
        return this->hash > rhs.hash;
    }
    bool operator<(const TileCacheEntry& rhs) const
    {
        return this->hash < rhs.hash;
    }
    bool operator==(const TileCacheEntry& rhs) const
    {
        return this->hash == rhs.hash;
    }
    bool operator!=(const TileCacheEntry& rhs) const
    {
        return this->hash != rhs.hash;
    }
};

static const TileCacheEntry InvalidTileCacheEntry = TileCacheEntry{ 0x3FF, 0x7FF, 0x7FF, 0xFFFFFFFF };

class TextureTileCache
{
public:

    struct CacheResult
    {
        Math::uint2 cached;
        bool didCache;
        TileCacheEntry evicted;
    };
    /// constructor
    TextureTileCache();
    /// destructor
    ~TextureTileCache();
    
    /// setup cache
    void Setup(uint tileSize, uint textureSize);
    /// get tile, if invalid coord, gets the last used, otherwise, bumps the use of it
    CacheResult Cache(TileCacheEntry entry);
    /// clear cache
    void Clear();
    /// Reset the cache without freeing memory
    void Reset();
private:
    struct Node
    {
        TileCacheEntry entry;
        Math::uint2 offset;
        IndexT prev;
        IndexT next;
    };

    /// insert at beginning of list
    void InsertBeginning(IndexT node);
    /// insert before another node
    void InsertBefore(IndexT node, IndexT newNode);
    /// detach node and fix tail & head
    void Remove(IndexT node);

    Util::FixedArray<Node> nodes;

    // the nodes are linked by index, because the cache is copied when its terrain instance moves in the allocator,
    // and pointers would keep pointing into the nodes of the cache it was copied from
    IndexT head;
    IndexT tail;
    Util::Dictionary<TileCacheEntry, IndexT> lookup;

    uint tiles;
    uint tileSize;
};

//------------------------------------------------------------------------------
/**
*/
inline 
TextureTileCache::TextureTileCache()
    : head(InvalidIndex)
    , tail(InvalidIndex)
    , tiles(0)
    , tileSize(0)
{
}

//------------------------------------------------------------------------------
/**
*/
inline 
TextureTileCache::~TextureTileCache()
{
}

//------------------------------------------------------------------------------
/**
*/
inline void 
TextureTileCache::Setup(uint tileSize, uint textureSize)
{
    this->tiles = textureSize / tileSize;
    this->tileSize = tileSize;

    // keep all nodes linearly in memory!
    this->nodes.Resize(this->tiles * this->tiles);

    this->Reset();
}

//------------------------------------------------------------------------------
/**
*/
inline TextureTileCache::CacheResult
TextureTileCache::Cache(TileCacheEntry entry)
{
    n_assert(entry != InvalidTileCacheEntry);

    CacheResult result;
    result.didCache = false;
    result.evicted = InvalidTileCacheEntry;

    IndexT index = this->lookup.FindIndex(entry);
    if (index == InvalidIndex)
    {
        // Grab the tail
        const IndexT nodeIndex = this->tail;
        Node& node = this->nodes[nodeIndex];
        this->Remove(nodeIndex);
        if (node.entry != InvalidTileCacheEntry)
        {
            this->lookup.Erase(node.entry);
            result.evicted = node.entry;
        }

        // make most recent
        this->InsertBeginning(nodeIndex);
        node.entry = entry;
        this->lookup.Add(entry, nodeIndex);

        // update entry
        result.cached = node.offset;
        result.didCache = true;
    }
    else
    {
        const IndexT nodeIndex = this->lookup.ValueAtIndex(index);
        result.cached = this->nodes[nodeIndex].offset;
        this->Remove(nodeIndex);
        this->InsertBeginning(nodeIndex);
    }
    return result;
}

//------------------------------------------------------------------------------
/**
*/
inline void 
TextureTileCache::Clear()
{
    this->head = InvalidIndex;
    this->tail = InvalidIndex;
    this->nodes.Clear();
    this->lookup.Clear();
}

//------------------------------------------------------------------------------
/**
*/
inline void
TextureTileCache::Reset()
{
    // setup storage
    this->head = InvalidIndex;
    this->tail = InvalidIndex;
    this->lookup.Clear();
    for (uint x = 0; x < this->tiles; x++)
    {
        for (uint y = 0; y < this->tiles; y++)
        {
            // calculate node index 2D->1D
            const IndexT index = x + y * this->tiles;

            // set the data, this will be static
            Node& node = this->nodes[index];
            node.offset = Math::uint2{ x * this->tileSize, y * this->tileSize };
            node.entry = InvalidTileCacheEntry;
            node.prev = InvalidIndex;
            node.next = InvalidIndex;

            // Add to linked list
            this->InsertBeginning(index);
        }
    }
}

//------------------------------------------------------------------------------
/**
*/
inline void 
TextureTileCache::InsertBeginning(IndexT node)
{
    if (this->head == InvalidIndex)
    {
        this->head = node;
        this->tail = node;
        this->nodes[node].prev = InvalidIndex;
        this->nodes[node].next = InvalidIndex;
    }
    else
    {
        this->InsertBefore(this->head, node);
    }
}

//------------------------------------------------------------------------------
/**
*/
inline void 
TextureTileCache::InsertBefore(IndexT node, IndexT newNode)
{
    const IndexT prev = this->nodes[node].prev;
    this->nodes[newNode].next = node;
    this->nodes[newNode].prev = prev;
    if (prev == InvalidIndex)
    {
        this->head = newNode;
    }
    else
    {
        this->nodes[prev].next = newNode;
    }
    this->nodes[node].prev = newNode;
}

//------------------------------------------------------------------------------
/**
*/
inline void 
TextureTileCache::Remove(IndexT node)
{
    const IndexT prev = this->nodes[node].prev;
    const IndexT next = this->nodes[node].next;

    // reassign neighbors
    if (prev == InvalidIndex)
    {
        this->head = next;
    }
    else
    {
        this->nodes[prev].next = next;
    }

    if (next == InvalidIndex)
    {
        this->tail = prev;
    }
    else
    {
        this->nodes[next].prev = prev;
    }

    this->nodes[node].next = InvalidIndex;
    this->nodes[node].prev = InvalidIndex;
}

} // namespace Terrain
