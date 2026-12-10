#pragma once
//------------------------------------------------------------------------------
/**
    Loads resources as streams and is updated for every ResourceServer::Update().

    Contains the names for the placeholder and failed-to-load resource names.
    When inheriting from this class, make sure to provide proper resource ids for:
        1. Placeholder resource
        2. Error resource

    If no placeholder resource is provided, the loader cannot execute asynchronously.
    If no error resource is provided and the resource fails to load, then the ResourceServer
    will raise an assertion. 

    Each resource pool also keeps a list of the resources loaded by it. Therefore,
    the ResourceServer is not responsible for maintaining which resources are loaded.

    The pool associates a resource name (StringAtom) with an id, such that it can be quickly
    retrieved. 
    
    When creating an instance of a resource, an ID is returned, this ID contains the following:
    32 bits (resource instance id), 24 bits (resource id) and 8 bits (loader id). The instance id
    is a recyclable number which uniquely identifies a single allocation. The next 24 bits is the
    internal ID for the resource, which is only loaded once. The last 8 bits identifies which loader
    created the resource. 

    Resources created with tags must also be removed using the tag. A tagged resource can only
    be discarded by using that tag. If a resource is loaded with a tag, it will remain bound
    to that tag, no matter what consecutive loads say. 
    
    @copyright
    (C) 2017-2020 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "ids/id.h"
#include "util/stringatom.h"
#include "io/stream.h"
#include "io/urn.h"
#include "io/path.h"
#include "resource.h"
#include "threading/threadid.h"
#include "threading/safequeue.h"
#include "ids/idpool.h"
#include <functional>

namespace Resources
{

enum LoadFlags
{
    None = 0x0,
    Create = 0x1,
    Update = 0x2,
    Reload = 0x4
};
__ImplementEnumBitOperators(LoadFlags);

class Resource;
class ResourceLoaderThread;
class ResourceLoader : public Core::RefCounted
{
    __DeclareAbstractClass(ResourceLoader);

public:
    /// constructor
    ResourceLoader();
    /// destructor
    virtual ~ResourceLoader();

    /// setup resource loader, initiates the placeholder and error resources if valid, so don't forget to run!
    virtual void Setup();
    /// stops the thread an async loader reads files on. A loader that reads in the calling thread
    /// has no such thread, so this is safe for either kind, and running it twice does nothing
    virtual void Discard();

    /// stop the worker thread this loader runs its jobs on, if it has one: a job already running
    /// finishes first, jobs still queued are never started. Afterwards, jobs asked of this loader
    /// run on the thread that asks them
    void StopAsyncThread();

    /// load placeholder and error resources
    virtual void LoadFallbackResources();

    /// clear pending unloads
    void ClearPendingUnloads();

    /// Create a resource from URI, returns project placeholder resource unless immediate
    Resources::ResourceId CreateResource(const IO::URI& res, const void* loadInfo, SizeT loadInfoSize, const Util::StringAtom& tag, std::function<void(const Resources::ResourceId)> success, std::function<void(const Resources::ResourceId)> failed, bool immediate, bool stream);
    /// Create a resoujrce using URN, the loader itself decides how to resolve the path
    Resources::ResourceId CreateResource(const IO::URN& res, const void* loadInfo, SizeT loadInfoSize, const Util::StringAtom& tag, std::function<void(const Resources::ResourceId)> success, std::function<void(const Resources::ResourceId)> failed, bool immediate, bool stream);
    /// Create a resoujrce using URN, the loader itself decides how to resolve the path
    Resources::ResourceId CreateResource(const IO::Path& res, const void* loadInfo, SizeT loadInfoSize, const Util::StringAtom& tag, std::function<void(const Resources::ResourceId)> success, std::function<void(const Resources::ResourceId)> failed, bool immediate, bool stream);
    /// discard container
    void DiscardResource(const Resources::ResourceId id);
    /// discard all resources associated with a tag
    void DiscardByTag(const Util::StringAtom& tag);
    /// Create new listener on resource
    void CreateListener(const Resources::ResourceId res, std::function<void(const Resources::ResourceId)> success, std::function<void(const Resources::ResourceId)> failed);

    /// get resource name
    const Resources::ResourceName& GetName(const Resources::ResourceId id) const;
    /// get resource usage from resource id
    const uint32_t GetUsage(const Resources::ResourceId id) const;
    /// get resource tag was first registered with
    const Util::StringAtom GetTag(const Resources::ResourceId id) const;
    /// get resource state
    const Resource::State GetState(const Resources::ResourceId id) const;
    /// get resource id by name, use with care
    const Resources::ResourceId GetId(const Resources::ResourceName& name) const;
    /// get the dictionary of all resource-id pairs
    const Util::Dictionary<Resources::ResourceName, Ids::Id32>& GetResources() const;
    /// returns true if pool has resource
    const bool HasResource(const Resources::ResourceId id) const;

    /// get the global identifier for this pool
    const int32_t& GetUniqueId() const;

    /// reload resource using resource name
    void ReloadResource(const Resources::ResourceName& res, std::function<void(const Resources::ResourceId)> success, std::function<void(const Resources::ResourceId)> failed);
    /// reload resource using resource id
    void ReloadResource(const Resources::ResourceId& id, std::function<void(const Resources::ResourceId)> success, std::function<void(const Resources::ResourceId)> failed);

    /// begin updating a resources lod
    void SetMinLod(const Resources::ResourceId& id, const float lod, bool immediate);

    /// struct for pending resources which are about to be loaded
    struct _PendingResourceLoad
    {
        Ids::Id32 entry;
        Util::StringAtom tag;
        bool inflight;
        bool immediate;
        bool reload;
        IndexT frame;
        float lod;
        LoadFlags flags;

        _PendingResourceLoad() : entry(-1) {};
    };

    struct _LoadMetaData
    {
        void* data;
        SizeT size;
    };

    struct _StreamData
    {
        Ptr<IO::Stream> stream;
        void* data;

        _StreamData()
            : stream(nullptr)
            , data(nullptr)
        {}

        _StreamData(const Ptr<IO::Stream>& stream, void* data)
            : stream(stream)
            , data(data)
        {}
    };

    struct ResourceInitOutput
    {
        ResourceUnknownId id;
        _StreamData loaderStreamData;

        ResourceInitOutput()
            : id(InvalidResourceUnknownId)
        {
        }
    };

    struct ResourceStreamOutput
    {
        uint loadedBits = 0x0;
        uint pendingBits = 0x0;
    };

    struct LoadState
    {
        uint requestedBits;
        uint pendingBits;
        uint loadedBits;
    };

    struct ResourceLoadJob
    {
        Util::String name;
        Util::String tag;
        Resource::State state;
        ResourceId id;
        LoadState loadState;
        _StreamData streamData;
        _LoadMetaData metadata;
        bool immediate;
        float lod;
        IndexT frameIndex;
        LoadFlags flags;

        static ResourceLoadJob FromPending(ResourceLoader* loader, IndexT frameIndex, const _PendingResourceLoad& load)
        {
            ResourceLoadJob job;
            job.name = loader->names[load.entry].Value();
            job.state = loader->states[load.entry];
            job.id = loader->resources[load.entry];
            job.loadState = loader->loadStates[load.entry];
            job.streamData = loader->streamDatas[load.entry];
            job.metadata = loader->metaData[load.entry];
            job.tag = load.tag.Value();
            job.immediate = load.immediate;
            job.lod = load.lod;
            job.frameIndex = frameIndex;
            job.flags = load.flags;
            return job;
        };
    };

    struct ResourceLoadOutput
    {
        _StreamData streamData;
        LoadState loadState;
        Resource::State state;
        ResourceId id;
        LoadFlags flags;
        ResourceLoadJob remainderJob;

        void UpdateLoaderState(ResourceLoader* loader) const
        {
            loader->streamDatas[id.loaderInstanceId] = this->streamData;
            loader->loadStates[id.loaderInstanceId] = this->loadState;
            loader->states[id.loaderInstanceId] = this->state;
            loader->resources[id.loaderInstanceId] = this->id;
        }
    };


protected:
    friend class ResourceServer;
    
    friend void ApplyLoadOutput(ResourceLoader* loader, const ResourceLoader::ResourceLoadOutput& output);
    friend void DispatchJob(ResourceLoader* loader, const ResourceLoader::ResourceLoadJob& job);
    friend ResourceLoadOutput _LoadInternal(ResourceLoader* loader, ResourceLoadJob res);

    /// Update loader internal state
    virtual void UpdateLoaderSyncState();

    /// struct for pending stream
    struct _PendingStreamLod
    {
        Resources::ResourceId id;
        float lod;
        bool immediate;

        _PendingStreamLod() : id(ResourceId::Invalid()) {};
    };

    struct _PendingResourceUnload
    {
        Resources::ResourceId resourceId;
    };

    /// callback functions to run when an associated resource is loaded (can be stacked)
    struct _Callbacks
    {
        std::function<void(const Resources::ResourceId)> success;
        std::function<void(const Resources::ResourceId)> failed;
    };


    static const uint32_t ResourceIndexGrow = 512;
    static int32_t UniquePoolCounter;

    /// Initialize and create the resource, optionally load if no subresource management is necessary
    virtual ResourceInitOutput InitializeResource(const ResourceLoadJob& job, const Ptr<IO::Stream>& stream) = 0;
    /// Stream resource
    virtual ResourceStreamOutput StreamResource(const ResourceLoadJob& job);
    /// perform a reload
    virtual ResourceInitOutput ReinitializeResource(const ResourceLoadJob& job, const Ptr<IO::Stream>& stream);

    /// Create load mask based on LOD. This will be used to determine if the resoure is fully loaded
    virtual uint LodMask(const _StreamData& stream, float lod, bool async) const;
    /// Set lod factor for resource
    virtual void RequestLOD(const Ids::Id32 entry, float lod) const;

    /// Register a reload listener callback
    void AddReloadListener(const std::function<void(Resources::ResourceId)>& callback);

    /// unload resource (overload to implement resource deallocation)
    virtual void Unload(const Resources::ResourceId id) = 0;
    /// update the resource loader, this is done every frame
    virtual void Update(IndexT frameIndex);

    /// Construct resource ID based on loader entry
    void SetupIdFromEntry(const Ids::Id32 entry, ResourceId& cacheEntry);

    /// run callbacks
    void RunCallbacks(Resource::State status, const Resources::ResourceId id);

    /// Issue async job
    void EnqueueJob(const std::function<void()>& func);

    struct _PlaceholderResource
    {
        IO::Path placeholderName;
        Resources::ResourceId placeholderId;
    };
    Util::FixedArray<_PlaceholderResource> placeholders;

    /// get placeholder based on resource name
    Resources::ResourceId GetPlaceholder(const Resources::ResourceName& name);

    /// these types need to be properly initiated in a subclass Setup function
    IO::Path placeholderResourceName;
    IO::Path failResourceName;

    Resources::ResourceId placeholderResourceId;
    Resources::ResourceId failResourceId;
    Util::StringAtom loaderExtension;
    bool async;

    Ptr<ResourceLoaderThread> streamerThread;
    std::function<void()> preJobFunc;
    std::function<void()> postJobFunc;
    Util::StringAtom streamerThreadName;

    Util::Array<IndexT> pendingLoads;
    Util::Array<_PendingResourceUnload> pendingUnloads;
    Util::Array<_PendingStreamLod> pendingStreamLods;
    Threading::SafeQueue<_PendingStreamLod> pendingStreamQueue;

    Util::Array<std::function<void(Resources::ResourceId)>> reloadListeners;

    Threading::SafeQueue<ResourceLoadOutput> loadOutputs;
    Util::Array<ResourceLoadJob> dependentJobs;

    Util::Dictionary<Resources::ResourceName, uint32_t> ids;
    Ids::IdPool resourceInstanceIndexPool;

    Util::FixedArray<Resources::ResourceName> names;
    Util::FixedArray<uint32_t> usage;
    Util::FixedArray<Util::StringAtom> tags;
    Util::FixedArray<Resource::State> states;
    Util::FixedArray<LoadState> loadStates;
    Util::FixedArray<ResourceId> resources;
    Util::FixedArray<Util::Array<_Callbacks>> callbacks;
    Util::FixedArray<_PendingResourceLoad> loads;
    Util::FixedArray<_LoadMetaData> metaData;
    Util::FixedArray<_StreamData> streamDatas;
    uint32_t uniqueResourceId;

    /// id in resource manager
    int32_t uniqueId;

    /// async section to sync callbacks and pending list with thread
    Threading::CriticalSection asyncSection;
    Threading::ThreadId creatorThread;
};


//------------------------------------------------------------------------------
/**
*/
inline const Resources::ResourceName&
ResourceLoader::GetName(const Resources::ResourceId id) const
{
    return this->names[id.loaderInstanceId];
}

//------------------------------------------------------------------------------
/**
*/
inline const uint32_t
ResourceLoader::GetUsage(const Resources::ResourceId id) const
{
    return this->usage[id.loaderInstanceId];
}

//------------------------------------------------------------------------------
/**
*/
inline const Util::StringAtom
ResourceLoader::GetTag(const Resources::ResourceId id) const
{
    return this->tags[id.loaderInstanceId];
}

//------------------------------------------------------------------------------
/**
*/
inline const Resources::Resource::State
ResourceLoader::GetState(const Resources::ResourceId id) const
{
    return this->states[id.loaderInstanceId];
}

//------------------------------------------------------------------------------
/**
*/
inline const Resources::ResourceId
ResourceLoader::GetId(const Resources::ResourceName& name) const
{
    IndexT i = this->ids.FindIndex(name);
    if (i == InvalidIndex)  return Resources::ResourceId::Invalid();
    else                    return this->resources[this->ids.ValueAtIndex(i)];
}

//------------------------------------------------------------------------------
/**
*/
inline const Util::Dictionary<Resources::ResourceName, Ids::Id32>&
ResourceLoader::GetResources() const
{
    return this->ids;
}

//------------------------------------------------------------------------------
/**
*/
inline const bool
ResourceLoader::HasResource(const Resources::ResourceId id) const
{
    return this->names.Size() > (SizeT)id.loaderInstanceId;
}

//------------------------------------------------------------------------------
/**
*/
inline const int32_t&
ResourceLoader::GetUniqueId() const
{
    return this->uniqueId;
}

} // namespace Resources
