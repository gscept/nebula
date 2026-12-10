//------------------------------------------------------------------------------
// resourceloader.cc
// (C)2017-2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "resourceloader.h"
#include "io/ioserver.h"
#include "resourceserver.h"
#include "profiling/profiling.h"

using namespace IO;
namespace Resources
{

int32_t ResourceLoader::UniquePoolCounter = 0;
__ImplementAbstractClass(Resources::ResourceLoader, 'RSLO', Core::RefCounted);
//------------------------------------------------------------------------------
/**
*/
ResourceLoader::ResourceLoader()
    : async(false)
{
    // maybe this is arrogant, just 1024 pending resources (actual resources that is) per loader?
    this->pendingLoads.Reserve(1024);
    this->pendingStreamLods.Reserve(1024);
    this->pendingStreamQueue.SetSignalOnEnqueueEnabled(false);
    this->creatorThread = Threading::Thread::GetMyThreadId();
}

//------------------------------------------------------------------------------
/**
*/
ResourceLoader::~ResourceLoader()
{
    // empty
}

//------------------------------------------------------------------------------
/**

*/
void
ResourceLoader::Setup()
{
    // implement loader-specific setups, such as placeholder and error resource ids, as well as the acceptable resource class
    this->uniqueResourceId = 0;
    this->uniqueId = UniquePoolCounter++;

    // set the async flag in the constructor of your subclass implementation of the resource pool
    if (this->async)
    {
        this->streamerThread = ResourceLoaderThread::Create();
        this->streamerThread->SetName(this->streamerThreadName.Value());
        this->streamerThread->Start();
    }
}

//------------------------------------------------------------------------------
/**
    Stops the thread that reads files for an async loader. A loader that reads in the calling thread
    has no such thread, so the check is what makes it safe to discard a loader of either kind, and it
    also means discarding a loader twice does nothing rather than complain.
*/
void
ResourceLoader::Discard()
{
    this->StopAsyncThread();
}

//------------------------------------------------------------------------------
/**
    The join waits for a job that is mid-run, so nothing this loader does is left
    reaching out of a thread once this returns.
*/
void
ResourceLoader::StopAsyncThread()
{
    if (this->streamerThread.isvalid())
    {
        this->streamerThread->Stop();
        this->streamerThread = nullptr;
    }
}

//------------------------------------------------------------------------------
/**
*/
void 
ResourceLoader::LoadFallbackResources()
{
    // load all placeholders
    for (IndexT i = 0; i < this->placeholders.Size(); i++)
    {
        this->placeholders[i].placeholderId = this->CreateResource(this->placeholders[i].placeholderName, nullptr, 0, "system"_atm, nullptr, nullptr, true, false);
        n_assert(this->placeholders[i].placeholderId != Resources::InvalidResourceId);
    }

    // load placeholder, don't load it async
    if (this->placeholderResourceName.IsFile())
    {
        this->placeholderResourceId = this->CreateResource(this->placeholderResourceName, nullptr, 0, "system"_atm, nullptr, nullptr, true, false);
        n_assert(this->placeholderResourceId != Resources::InvalidResourceId);
    }

    // load error, don't load it async
    if (this->failResourceName.IsFile())
    {
        this->failResourceId = this->CreateResource(this->failResourceName, nullptr, 0, "system"_atm, nullptr, nullptr, true, false);
        n_assert(this->failResourceId != Resources::InvalidResourceId);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
ResourceLoader::UpdateLoaderSyncState()
{
    // Empty
}

//------------------------------------------------------------------------------
/**
*/
ResourceLoader::ResourceStreamOutput
ResourceLoader::StreamResource(const ResourceLoadJob& job)
{
    // Assume the loader doesn't support streaming, whereby all data is loaded on initialize
    return ResourceStreamOutput{ .loadedBits = 0xFFFFFFFF, .pendingBits = 0x0 };
}

//------------------------------------------------------------------------------
/**
*/
ResourceLoader::ResourceInitOutput
ResourceLoader::ReinitializeResource(const ResourceLoadJob& job, const Ptr<IO::Stream>& stream)
{
    // Assume the loader doesn't support streaming, whereby all data is loaded on initialize
    ResourceInitOutput ret;
    ret.id = job.id.resource;
    ret.loaderStreamData.data = nullptr;
    ret.loaderStreamData.stream = stream;
    return ret;
}

//------------------------------------------------------------------------------
/**
*/
uint
ResourceLoader::LodMask(const _StreamData& stream, float lod, bool async) const
{
    return 0xFFFFFFFF;
}

//------------------------------------------------------------------------------
/**
*/
void
ResourceLoader::RequestLOD(const Ids::Id32 entry, float lod) const
{
    // Do nothing
}

//------------------------------------------------------------------------------
/**
*/
void
ResourceLoader::AddReloadListener(const std::function<void(Resources::ResourceId)>& callback)
{
    this->reloadListeners.Append(callback);
}

//------------------------------------------------------------------------------
/**
*/
void
ApplyLoadOutput(ResourceLoader* loader, const ResourceLoader::ResourceLoadOutput& output)
{
    output.UpdateLoaderState(loader);
    if (output.state == Resource::Loaded || output.state == Resource::Failed)
    {
        loader->RunCallbacks(output.state, output.id);
        if (AllBits(output.flags, LoadFlags::Reload)  && !loader->reloadListeners.IsEmpty())
        {
            for (const auto& callback : loader->reloadListeners)
            {
                callback(output.id);
            }
        }
    }
    else
        loader->dependentJobs.Append(output.remainderJob);
}

//------------------------------------------------------------------------------
/**
*/
void
DispatchJob(ResourceLoader* loader, const ResourceLoader::ResourceLoadJob& job)
{
    if (loader->async && !job.immediate)
    {
        // Create and send off job to thread
        auto jobFunc = [loader, job]() -> void
        {
            ResourceLoader::ResourceLoadOutput output = _LoadInternal(loader, job);
            loader->loadOutputs.Enqueue(output);
        };
        loader->EnqueueJob(jobFunc);
    }
    else
    {
        // Perform immediate load and update the state of the loader
        ResourceLoader::ResourceLoadOutput output = _LoadInternal(loader, job);
        ApplyLoadOutput(loader, output);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
ResourceLoader::ClearPendingUnloads()
{
    // go through pending unloads
    for (IndexT i = this->pendingUnloads.Size() - 1; i >= 0; i--)
    {
        const _PendingResourceUnload& unload = this->pendingUnloads[i];
        const Ids::Id32 entry = unload.resourceId.loaderInstanceId;

        // asked for again since it was discarded, it stays
        if (this->usage[entry] > 0)
        {
            this->pendingUnloads.EraseIndex(i);
            continue;
        }

        // a load still in flight lands in this entry, it is unloaded once it has
        const Resource::State state = this->states[entry];
        if (state == Resource::Pending)
            continue;

        // the id the discard was given is the placeholder's while the resource was loading, and the
        // fail resource's for one that failed, neither is this entry's to unload
        this->states[entry] = Resource::Unloaded;
        if (state == Resource::Loaded)
        {
            Resources::ResourceId loaded = unload.resourceId;
            loaded.resourceId = this->resources[entry].resourceId;
            loaded.generation = this->resources[entry].generation;
            this->Unload(loaded);
        }

        this->streamDatas[unload.resourceId.loaderInstanceId] = {};
        this->metaData[unload.resourceId.loaderInstanceId] = {};
        Memory::Free(Memory::ScratchHeap, this->metaData[unload.resourceId.loaderInstanceId].data);

        // give up the resource id
        this->resourceInstanceIndexPool.Dealloc(unload.resourceId.loaderInstanceId);

        // remove pending unload if not Pending or Loaded (so explicitly Unloaded or Failed)
        this->pendingUnloads.EraseIndex(i);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
ResourceLoader::Update(IndexT frameIndex)
{
    N_SCOPE(ResourceLoader_Update, Resources);

    // Update the state of round trip resources
    this->UpdateLoaderSyncState();

    // Iterate through async outputs and update loader state
    Util::Array<ResourceLoadOutput, 128> asyncOutputs;
    this->loadOutputs.DequeueAll(asyncOutputs);
    for (auto output : asyncOutputs)
    {
        ApplyLoadOutput(this, output);
    }

    // Make a copy since ImmediateJob might add jobs to the dependentJobs list
    Util::FixedArray<ResourceLoadJob, false> dependencyJobs = this->dependentJobs;
    this->dependentJobs.Clear();
    for (const auto& job : dependencyJobs)
    {
        DispatchJob(this, job);
    }

    ClearPendingUnloads();

    for (IndexT i = 0; i < this->pendingLoads.Size(); i++)
    {
        _PendingResourceLoad& resourceLoad = this->loads[this->pendingLoads[i]];
        Resource::State state = this->states[resourceLoad.entry];

        // A queued load can be overtaken, by an immediate load or by being unloaded, before it gets here.
        // Its callbacks have run already, and loading an unloaded resource would load into a freed slot, so skip it
        if (state != Resource::Pending)
        {
            static const char* StateNames[] = { "pending", "loaded", "reloaded", "failed", "unloaded" };
            n_log_warn(Resource Loader, "Skipping the queued load of '%s', it's %s already\n", this->names[resourceLoad.entry].Value(), StateNames[state]);
            continue;
        }
        resourceLoad.inflight = true;

        LoadState loadState = this->loadStates[resourceLoad.entry];
        ResourceLoadJob job = ResourceLoadJob::FromPending(this, frameIndex, resourceLoad);
        DispatchJob(this, job);

        resourceLoad.flags = LoadFlags::None;
    }
    this->pendingLoads.Clear();

    // go through pending lod streams
    Util::Array<_PendingStreamLod, 128> pendingStreams;
    this->pendingStreamQueue.DequeueAll(pendingStreams);
    this->pendingStreamLods.AppendArray(pendingStreams.Begin(), pendingStreams.Size()); 
    for (IndexT i = this->pendingStreamLods.Size() - 1; i >= 0; i--)
    {
        const _PendingStreamLod& streamLod = this->pendingStreamLods[i];

        if (this->states[streamLod.id.loaderInstanceId] == Resource::Loaded)
        {
            this->states[streamLod.id.loaderInstanceId] = Resource::Pending;

            _PendingResourceLoad& load = this->loads[streamLod.id.loaderInstanceId];
            load.lod = streamLod.lod;
            load.flags |= LoadFlags::Update;

            // Update state to continue streaming
            this->pendingLoads.Append(streamLod.id.loaderInstanceId);

            this->pendingStreamLods.EraseIndex(i);
            i--;
        }
        else if (this->states[streamLod.id.loaderInstanceId] == Resource::Unloaded)
        {
            // If resource was unloaded before streaming started, remove the request
            this->pendingStreamLods.EraseIndex(i);
            i--;
        }
    }
}

//------------------------------------------------------------------------------
/**
*/
void
ResourceLoader::SetupIdFromEntry(const Ids::Id32 entry, ResourceId& cacheEntry)
{
    const Resource::State state = this->states[entry];
    switch (state)
    {
        case Resource::State::Loaded:
            cacheEntry.resourceId = this->resources[entry].resourceId;
            cacheEntry.generation = this->resources[entry].generation;
            break;
        case Resource::State::Failed:
            cacheEntry.resourceId = this->failResourceId.resourceId;
            cacheEntry.generation = this->failResourceId.generation;
            break;
        case Resource::State::Pending:
        case Resource::State::Unloaded:
            cacheEntry.resourceId = this->placeholderResourceId.resourceId;
            cacheEntry.generation = this->placeholderResourceId.generation;
            break;
    }
}

//------------------------------------------------------------------------------
/**
    Run all callbacks pending on a resource, must be within the critical section!
*/
void
ResourceLoader::RunCallbacks(Resource::State status, const Resources::ResourceId id)
{
    Util::Array<_Callbacks>& cbls = this->callbacks[id.loaderInstanceId];
    IndexT i;
    for (i = cbls.Size() - 1; i >= 0; i--)
    {
        _Callbacks& cbl = cbls[i];
        if (status == Resource::Loaded && cbl.success != nullptr)	
            cbl.success(id);
        else if (status == Resource::Failed && cbl.failed != nullptr)
            cbl.failed(id);
        cbls.EraseIndexSwap(i);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
ResourceLoader::EnqueueJob(const std::function<void()>& func)
{
    // after shutdown has stopped the worker threads, a job asked of the loader runs right here:
    // shutdown still releases resources through the loaders, and loading inline keeps that working
    if (!this->streamerThread.isvalid())
    {
        func();
        return;
    }
    this->streamerThread->jobs.Enqueue(func);
}

//------------------------------------------------------------------------------
/**
*/
Resources::ResourceId
ResourceLoader::GetPlaceholder(const Resources::ResourceName& name)
{
    n_assert(this->placeholders.Size() > 0);
    return this->placeholders[0].placeholderId;
}

//------------------------------------------------------------------------------
/**
*/
ResourceLoader::ResourceLoadOutput
_LoadInternal(ResourceLoader* loader, ResourceLoader::ResourceLoadJob job)
{
    ResourceLoader::ResourceStreamOutput streamResult;
    streamResult.pendingBits = job.loadState.pendingBits;
    streamResult.loadedBits = job.loadState.loadedBits;

    if (AllBits(job.flags, LoadFlags::Create))
    {
        // construct stream
        Ptr<Stream> stream = IO::CreateStream(job.name.AsCharPtr());
        stream->SetAccessMode(Stream::ReadAccess);
        if (stream->Open())
        {
            // If new resource, initialize it
            ResourceLoader::ResourceInitOutput initResult;
            if (AllBits(job.flags, LoadFlags::Create | LoadFlags::Reload))
                initResult = loader->ReinitializeResource(job, stream);
            else if (AllBits(job.flags, LoadFlags::Create))
                initResult = loader->InitializeResource(job, stream);
                
            job.streamData = initResult.loaderStreamData;
            job.id.resourceId = initResult.id.resourceId;
            job.id.generation = initResult.id.generation;

            // Get the requested load bits based on the stream data
            job.loadState.requestedBits = loader->LodMask(job.streamData, job.lod, !job.immediate);
            job.flags &= ~LoadFlags::Create;

            if (job.immediate)
            {
                if (initResult.id != InvalidResourceUnknownId)
                {
                    job.loadState.loadedBits = job.loadState.requestedBits;
                    job.state = Resource::Loaded;
                }
                else
                {
                    job.loadState.loadedBits = 0;
                    job.state = Resource::Failed;
                }
                goto skip_stream;
            }

            if (initResult.id == InvalidResourceUnknownId)
            {
                // If the initialize failed, it means the file is invalid or can't be found
                job.state = Resource::Failed;
                job.id.resourceId = loader->failResourceId.resourceId;
                job.id.generation = loader->failResourceId.generation;
                n_log(Resource Loader, "Failed to load resource %s", job.name.AsCharPtr());
                goto skip_stream;
            }
        }
        else
        {
            job.id.resourceId = loader->failResourceId.resourceId;
            job.id.generation = loader->failResourceId.generation;
            n_log(Resource Loader, "Failed to load resource %s", job.name.AsCharPtr());
            job.state = Resource::Failed;
            goto skip_stream;
        }
    }

    if (AllBits(job.flags, LoadFlags::Update))
    {
        job.loadState.requestedBits |= loader->LodMask(job.streamData, job.lod, true);
    }

    if (job.loadState.requestedBits != job.loadState.loadedBits)
    {
        // If successful, begin streaming its data
        streamResult = loader->StreamResource(job);
        job.loadState.pendingBits = streamResult.pendingBits;
        job.loadState.loadedBits = streamResult.loadedBits;
    }

    if (AllBits(streamResult.loadedBits, job.loadState.requestedBits))
    {
        job.state = Resource::Loaded;
    }
    else
    {
        job.state = Resource::Pending;
    }

skip_stream:
    /// Enqueue resource load output
    ResourceLoader::ResourceLoadOutput output;
    output.streamData = job.streamData;
    output.loadState = job.loadState;
    output.state = job.state;
    output.id = job.id;
    output.flags = job.flags;
    output.remainderJob = job;

    return output;
}

//------------------------------------------------------------------------------
/**
*/
Resources::ResourceId
Resources::ResourceLoader::CreateResource(const IO::URI& path, const void* loadInfo, SizeT loadInfoSize, const Util::StringAtom& tag, std::function<void(const Resources::ResourceId)> success, std::function<void(const Resources::ResourceId)> failed, bool immediate, bool stream)
{
    // this assert should maybe be removed in favor of putting things on a queue if called from another thread
    n_assert(Threading::Thread::GetMyThreadId() == this->creatorThread);

    // Store the file path as ID for the file
    IndexT i = this->ids.FindIndex(path.GetHostAndLocalPath());

    // Setup return value as placeholder by default
    ResourceId ret = this->placeholderResourceId;

    if (i == InvalidIndex)
    {
        // allocate new index for the allocator
        Ids::Id32 instanceId = this->resourceInstanceIndexPool.Alloc(); // this is the ID of the container

        // create new resource id, if need be, grow the container list
        if (instanceId >= (uint)this->names.Size())
        {
            this->names.Resize(this->names.Size() + ResourceIndexGrow);
            this->usage.Resize(this->usage.Size() + ResourceIndexGrow);
            this->tags.Resize(this->tags.Size() + ResourceIndexGrow);
            this->states.Resize(this->states.Size() + ResourceIndexGrow);
            this->loadStates.Resize(this->loadStates.Size() + ResourceIndexGrow);
            this->resources.Resize(this->resources.Size() + ResourceIndexGrow);
            this->callbacks.Resize(this->callbacks.Size() + ResourceIndexGrow);
            this->loads.Resize(this->loads.Size() + ResourceIndexGrow);
            this->metaData.Resize(this->metaData.Size() + ResourceIndexGrow);
            this->streamDatas.Resize(this->streamDatas.Size() + ResourceIndexGrow);
        }

        // add the resource name to the resource id
        this->names[instanceId] = path.GetHostAndLocalPath();
        this->usage[instanceId] = 1;
        this->tags[instanceId] = tag;
        this->states[instanceId] = Resource::Pending;

        this->loadStates[instanceId] = LoadState{ .requestedBits = 0xFFFFFFFF, .pendingBits = 0x0, .loadedBits = 0x0 };

        // allocate metadata if present
        _LoadMetaData metaData;
        if (loadInfo != nullptr)
        {
            metaData.data = Memory::Alloc(Memory::ScratchHeap, loadInfoSize);
            metaData.size = loadInfoSize;
            memcpy(metaData.data, loadInfo, loadInfoSize);
        }
        else
        {
            metaData.data = nullptr;
            metaData.size = 0;
        }
        this->metaData[instanceId] = metaData;
        this->streamDatas[instanceId] = {};

        ret.loaderInstanceId = instanceId;
        ret.loaderIndex = this->uniqueId;
        this->resources[instanceId] = ret;

        _PendingResourceLoad pending;
        pending.entry = instanceId;
        pending.tag = tag;
        pending.inflight = false;
        pending.immediate = immediate;
        pending.reload = false;
        pending.lod = stream ? 1.0f : 0.0f;
        pending.flags = LoadFlags::Create;
        this->loads[instanceId] = pending;

        // add mapping between resource name and resource being loaded
        this->ids.Add(path.GetHostAndLocalPath(), instanceId);

        if (immediate)
        {
            ResourceLoadJob job = ResourceLoadJob::FromPending(this, -1, pending);
            ResourceLoadOutput output = _LoadInternal(this, job);
            output.UpdateLoaderState(this);
            SetupIdFromEntry(output.id.loaderInstanceId, ret);
            if (output.state == Resource::Loaded && success != nullptr)
                success(ret);
            else if (output.state == Resource::Failed && failed != nullptr)
                failed(ret);
        }
        else
        {
            this->pendingLoads.Append(instanceId);
            if (success != nullptr || failed != nullptr)
            {
                // we need not worry about the thread, since this resource is new
                this->callbacks[instanceId].Append({ success, failed });
            }
        }
    }
    else // this means the resource container is already created, and it may or may not be pending
    {
        // Get id of previously created resource
        Ids::Id32 instanceId = this->ids.ValueAtIndex(i);

        // bump usage
        this->usage[instanceId]++;

        // start the async section, the loader might change the resource state
        ret = this->resources[instanceId];
        
        // If the resource isn't pending, call the fail or success callback immediately
        const Resource::State state = this->states[instanceId];
        if (state == Resource::Loaded && success != nullptr)
            success(ret);
        else if (state == Resource::Failed && failed != nullptr)
            failed(ret);
        else if (state == Resource::Pending)
        {
            // this resource should now be in the pending list
            n_assert(i != InvalidIndex);

            // pending resource may not be in-flight in thread
            _PendingResourceLoad& pend = this->loads[instanceId];
            bool loadImmediate = immediate;
            if (pend.inflight && pend.immediate != immediate)
            {
                // with the worker thread stopped (shutdown), there is nobody left to wait for:
                // the in-flight flag can no longer hold the load up, it goes synchronous here
                if (this->streamerThread.isvalid())
                    this->streamerThread->Wait();

                // If the job is inflight, we request it immediately but it's inflight as async, there is not much we can do
                n_log(Resource Loader, "Attempting to load %s synchronously when it's already inflight as async will stall the loader thread",
                    path.GetHostAndLocalPath().AsCharPtr());

                // Loaded already
                loadImmediate = false;
            }

            if (loadImmediate)
            {
                // If we swap the immediateness, then load
                pend.immediate = immediate;

                // Find the pending load and cancel it
                IndexT index = this->pendingLoads.FindIndex(instanceId);
                n_assert(index != InvalidIndex);
                this->pendingLoads.EraseIndex(index);

                // Load
                ResourceLoadJob job = ResourceLoadJob::FromPending(this, -1, pend);
                ResourceLoadOutput output = _LoadInternal(this, job);
                output.UpdateLoaderState(this);
                SetupIdFromEntry(output.id.loaderInstanceId, ret);

                job.flags = Resources::LoadFlags::None;
                if (output.state == Resource::Loaded && success != nullptr)
                    success(ret);
                else if (output.state == Resource::Failed && failed != nullptr)
                    failed(ret);

                // Call all stacked callbacks too
                for (auto& callback : this->callbacks[instanceId])
                {
                    if (output.state == Resource::Loaded && callback.success != nullptr)
                        callback.success(ret);
                    else if (output.state == Resource::Failed && callback.failed != nullptr)
                        callback.failed(ret);
                }
                this->callbacks[instanceId].Clear();
            }
            else
            {
                // since we are pending and inside the async section, it means the resource is not loaded yet, which means its safe to add the callback
                this->callbacks[instanceId].Append({success, failed});
            }            
        }
        else if (state == Resource::Unloaded)
        {
            // allocate metadata if present
            _LoadMetaData metaData;
            if (loadInfo != nullptr)
            {
                metaData.data = Memory::Alloc(Memory::ScratchHeap, loadInfoSize);
                metaData.size = loadInfoSize;
                memcpy(metaData.data, loadInfo, loadInfoSize);
            }
            else
            {
                metaData.data = nullptr;
                metaData.size = 0;
            }
            this->metaData[instanceId] = metaData;

            _PendingResourceLoad pending;
            pending.entry = instanceId;
            pending.tag = tag;
            pending.inflight = false;
            pending.immediate = immediate;
            pending.reload = false;
            pending.lod = stream ? 1.0f : 0.0f;
            pending.flags = LoadFlags::Create;
            this->states[instanceId] = Resource::Pending;
            this->loads[instanceId] = pending;

            if (immediate)
            {
                ResourceLoadJob job = ResourceLoadJob::FromPending(this, -1, pending);
                ResourceLoadOutput output = _LoadInternal(this, job);
                output.UpdateLoaderState(this);
                SetupIdFromEntry(output.id.loaderInstanceId, ret);
                if (output.state == Resource::Loaded && success != nullptr)
                {
                    success(ret);
                }
                else if (output.state == Resource::Failed && failed != nullptr)
                {
                    ret = this->failResourceId;
                    failed(ret);
                }
            }
            else
            {
                this->pendingLoads.Append(instanceId);
                if (success != nullptr || failed != nullptr)
                {
                    // if unloaded, the callbacks array can safetly be assumed to be empty
                    this->callbacks[instanceId].Append({ success, failed });
                }
            }
        }
    }

    return ret;
}

//------------------------------------------------------------------------------
/**
*/
Resources::ResourceId
ResourceLoader::CreateResource(
    const IO::Path& res,
    const void* loadInfo,
    SizeT loadInfoSize,
    const Util::StringAtom& tag,
    std::function<void(const Resources::ResourceId)> success,
    std::function<void(const Resources::ResourceId)> failed,
    bool immediate,
    bool stream
)
{
    return CreateResource(res.ExportURI(), loadInfo, loadInfoSize, tag, success, failed, immediate, stream);
}

//------------------------------------------------------------------------------
/**
*/
void
Resources::ResourceLoader::DiscardResource(const Resources::ResourceId id)
{
    n_assert(Threading::Thread::GetMyThreadId() == this->creatorThread);
    if (id != this->placeholderResourceId && id != this->failResourceId)
    {        
        if (this->states[id.loaderInstanceId] == Resource::Loaded)
        {
            n_assert(this->usage[id.loaderInstanceId] > 0);
            this->usage[id.loaderInstanceId]--;
            if (this->usage[id.loaderInstanceId] == 0)
            {
                // add pending unload, it will be unloaded once loaded
                this->pendingUnloads.Append({ id });

                if (this->streamDatas[id.loaderInstanceId].stream.isvalid())
                {
                    if (this->streamDatas[id.loaderInstanceId].stream->IsMapped())
                        this->streamDatas[id.loaderInstanceId].stream->MemoryUnmap();
                    this->streamDatas[id.loaderInstanceId].stream->Close();
                }
                
                this->ids.Erase(this->names[id.loaderInstanceId]);
            }
        }
    }
#if N_DEBUG
    else
    {
        n_warning("Trying to delete placeholder or fail resource!\n");
    }
#endif
}

//------------------------------------------------------------------------------
/**
*/
void
ResourceLoader::DiscardByTag(const Util::StringAtom& tag)
{
    n_assert(Threading::Thread::GetMyThreadId() == this->creatorThread);
    IndexT i;
    for (i = 0; i < this->tags.Size(); i++)
    {
        if (this->tags[i] == tag)
        {
            Resources::ResourceId id = this->resources[this->ids[this->names[i]]];
            n_assert(this->usage[id.loaderInstanceId] > 0);
            this->usage[id.loaderInstanceId]--;
            if (this->usage[id.loaderInstanceId] == 0)
            {
                // add pending unload, it will be unloaded once loaded
                this->pendingUnloads.Append({ id });
            }
            this->tags[i] = "";
        }
    }
}

//------------------------------------------------------------------------------
/**
*/
void
ResourceLoader::CreateListener(
    const Resources::ResourceId res,
    std::function<void(const Resources::ResourceId)> success,
    std::function<void(const Resources::ResourceId)> failed
)
{
    // this assert should maybe be removed in favor of putting things on a queue if called from another thread
    n_assert(Threading::Thread::GetMyThreadId() == this->creatorThread);

    n_assert(this->states.Size() > res.loaderInstanceId);
    const auto state = this->states[res.loaderInstanceId];
    if (state == Resource::Loaded)
    {
        if (success != nullptr)
            success(res);
    }
    else if (state == Resource::Failed)
    {
        if (failed != nullptr)
            failed(this->failResourceId);
    }
    else
    {
        this->callbacks[res.loaderInstanceId].Append(_Callbacks {success, failed});
    }
}

//------------------------------------------------------------------------------
/**
*/
void 
ResourceLoader::ReloadResource(const Resources::ResourceName& res, std::function<void(const Resources::ResourceId)> success, std::function<void(const Resources::ResourceId)> failed)
{
    n_assert(Threading::Thread::GetMyThreadId() == this->creatorThread);
    IndexT i = this->ids.FindIndex(IO::URI(res.Value()).LocalPath());
    if (i != InvalidIndex)
    {
        // get id of resource
        Resources::ResourceId ret = this->ids.ValueAtIndex(i);

        // Reinitializing frees the stream data of the previous load, which a pending load is still using,
        // and a failed resource shares the loader's fail resource, so only reload what has actually been loaded.
        // A pending load reads the file when it runs, so it picks up the new contents anyway
        const Resource::State state = this->states[ret.loaderInstanceId];
        if (state != Resource::Loaded && state != Resource::Reloaded)
        {
            n_log(Resources, "Skipping reload of '%s', it's not loaded (state %d)\n", res.AsString().AsCharPtr(), (int)state);
            return;
        }

        _PendingResourceLoad pending;
        pending.entry = ret.loaderInstanceId;
        pending.tag = this->tags[ret.loaderInstanceId];
        pending.inflight = false;
        pending.immediate = false;
        pending.reload = true;
        pending.lod = 1.0f;
        pending.flags = LoadFlags::Create | LoadFlags::Reload;

        this->loads[ret.loaderInstanceId] = pending;
        this->states[ret.loaderInstanceId] = Resource::Pending;
        this->loadStates[ret.loaderInstanceId] = LoadState{ .requestedBits = 0xFFFFFFFF, .pendingBits = 0x0, .loadedBits = 0x0 };
        this->callbacks[ret.loaderInstanceId].Append({ success, failed });
        this->pendingLoads.Append(ret.loaderInstanceId);
    }
    else
    {
        n_log_warn(Resources, "Resource '%s' has to be loaded before it can be reloaded\n", res.AsString().AsCharPtr());
    }
}

//------------------------------------------------------------------------------
/**
*/
void 
ResourceLoader::ReloadResource(const Resources::ResourceId& id, std::function<void(const Resources::ResourceId)> success, std::function<void(const Resources::ResourceId)> failed)
{
    n_assert(Threading::Thread::GetMyThreadId() == this->creatorThread);
    n_assert_fmt(id != Resources::ResourceId::Invalid(), "Resource %d is not loaded, it has to be before it can be reloaded", id.HashCode());

    _PendingResourceLoad pending;
    pending.entry = id.loaderInstanceId;
    pending.tag = this->tags[id.loaderInstanceId];
    pending.inflight = false;
    pending.immediate = false;
    pending.reload = true;
    pending.lod = 1.0f;
    pending.flags = LoadFlags::Create;

    this->loads[id.loaderInstanceId] = pending;
    this->states[id.loaderInstanceId] = Resource::Pending;
    this->loadStates[id.loaderInstanceId] = LoadState{ .requestedBits = 0xFFFFFFFF, .pendingBits = 0x0, .loadedBits = 0x0 };
    this->callbacks[id.loaderInstanceId].Append({ success, failed });
    this->pendingLoads.Append(id.loaderInstanceId);
}

//------------------------------------------------------------------------------
/**
*/
void 
ResourceLoader::SetMinLod(const Resources::ResourceId& id, const float lod, bool immediate)
{
    if (immediate)
    {
        n_assert(Threading::Thread::GetMyThreadId() == this->creatorThread);
        _PendingResourceLoad& load = this->loads[id.loaderInstanceId];
        load.lod = lod;
        load.flags |= LoadFlags::Update;
        load.immediate = immediate;
        ResourceLoadJob job = ResourceLoadJob::FromPending(this, -1, load);
        ResourceLoadOutput output = _LoadInternal(this, job);
        output.UpdateLoaderState(this);
    }
    else
    {
        _PendingStreamLod pending;
        pending.id = id;
        pending.lod = lod;
        pending.immediate = immediate;
        this->pendingStreamQueue.Enqueue(pending);
    }
}

} // namespace Resources
