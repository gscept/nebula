//------------------------------------------------------------------------------
// resourceserver.cc
// (C)2017-2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "resourceserver.h"
#include "profiling/profiling.h"
#include "io/ioserver.h"
#include "attr/attribute.h"

#if NEBULA_DEBUG
#include "core/sysfunc.h"
#endif


namespace Resources
{

__ImplementClass(Resources::ResourceServer, 'RMGR', Core::RefCounted);
__ImplementInterfaceSingleton(Resources::ResourceServer);

//------------------------------------------------------------------------------
/**
*/
ResourceServer::ResourceServer()
{
    __ConstructSingleton;
    this->open = false;
}

//------------------------------------------------------------------------------
/**
*/
ResourceServer::~ResourceServer()
{
    __DestructSingleton;
    n_assert(!this->open); // make sure to call close before destroying the object
}

//------------------------------------------------------------------------------
/**
*/
void
ResourceServer::Open()
{
    n_assert(!this->open);
    this->loaders.Reserve(256); // lower 8 bits of resource id can only get to 256
    this->open = true;
}

//------------------------------------------------------------------------------
/**
*/
void
ResourceServer::Close()
{
    n_assert(this->open);

#if NEBULA_DEBUG
    // report any resources which have not been unloaded
    bool hasLeaks = false;
    Core::SysFunc::DebugOut("\n\n******** NEBULA RESOURCE MANAGER ********\n Beginning of resource leak report:");
    for (IndexT i = 0; i < this->loaders.Size(); i++)
    {
        Ptr<ResourceLoader> pool = this->loaders[i];
        if (!pool.isvalid())
        {
            continue;
        }
        for (auto & kvp : pool->ids)
        {
            const auto resource = pool->resources[kvp.Value()];
            if (pool->GetUsage(resource) != 0)
            {
                const Resources::ResourceName& name = kvp.Key();
                Util::String msg = Util::String::Sprintf("Resource <%s> (id %d) from pool %d is not unloaded, usage is '%d'\n", name.Value(), resource.resourceId, pool->uniqueId, pool->GetUsage(resource));
                Core::SysFunc::DebugOut(msg.AsCharPtr());
                hasLeaks = true;
            }
        }       
    }

    if (!hasLeaks)
    {
        Util::String msg = Util::String::Sprintf("\n\n******** NEBULA RESOURCE MANAGER ********\n All resources were properly freed!\n\n");
        Core::SysFunc::DebugOut(msg.AsCharPtr());
    }

#endif
    this->loaders.Clear();
    this->extensionMap.Clear();
    this->open = false;
}

//------------------------------------------------------------------------------
/**
*/
void
ResourceServer::StopResourceLoading()
{
    n_assert(this->open);

    for (IndexT i = 0; i < this->loaders.Size(); i++)
    {
        if (this->loaders[i].isvalid())
            this->loaders[i]->StopAsyncThread();
    }
}

//------------------------------------------------------------------------------
/**
*/
void
ResourceServer::RegisterStreamLoader(const Util::StringAtom& ext, const Ptr<ResourceLoader>& loader)
{
    n_assert(this->open);

    // a loader may be registered for several extensions, like an URN type and a file extension,
    // it keeps one slot so every extension resolves to the same loader
    IndexT index = this->loaders.FindIndex(loader);
    if (index == InvalidIndex)
    {
        this->loaders.Append(loader);
        index = this->loaders.Size() - 1;
        this->typeMap.Add(loader->GetRtti(), index);
    }
    this->extensionMap.Add(ext, index);

    // resource ids name their loader by its slot here, which is only known now. The counter Setup
    // assigns matches it only if every loader is set up and registered once, in the same order
    loader->uniqueId = index;
}

//------------------------------------------------------------------------------
/**
*/
void
ResourceServer::DeregisterStreamLoader(const Util::StringAtom& ext, const Ptr<ResourceLoader>& loader)
{
    n_assert(this->open);
    n_assert(this->extensionMap.Contains(ext));

    IndexT loaderIdx = this->extensionMap[ext];
    this->extensionMap.Erase(ext);

    // the loader stays while another extension still uses it
    for (IndexT i = 0; i < this->extensionMap.Size(); i++)
    {
        if (this->extensionMap.ValueAtIndex(i) == loaderIdx)
        {
            return;
        }
    }
    this->loaders[loaderIdx] = nullptr;
    this->typeMap.Erase(loader->GetRtti());

    loader->ClearPendingUnloads();
    for (auto& kvp : loader->ids)
    {
        const auto resource = loader->resources[kvp.Value()];
        if (loader->GetUsage(resource) != 0)
        {
            const Resources::ResourceName& name = kvp.Key();
            Util::String msg = Util::String::Sprintf("Resource <%s> (id %d) from pool %d is not unloaded, usage is '%d'\n", name.Value(), resource.resourceId, loader->uniqueId, loader->GetUsage(resource));
            Core::SysFunc::DebugOut(msg.AsCharPtr());
        }
    }
}

//------------------------------------------------------------------------------
/**
*/
void 
ResourceServer::LoadDefaultResources()
{
    n_assert(this->open);
    IndexT i;
    for (i = 0; i < this->loaders.Size(); i++)
    {
        this->loaders[i]->LoadFallbackResources();
    }
}

//------------------------------------------------------------------------------
/**
*/
void
ResourceServer::Update(IndexT frameIndex)
{
    N_SCOPE(Update, Resources);
    IndexT i;
    for (i = 0; i < this->loaders.Size(); i++)
    {
        const Ptr<ResourceLoader>& loader = this->loaders[i];
        loader->Update(frameIndex);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
ResourceServer::DiscardResources(const Util::StringAtom& tag)
{
    IndexT i;
    for (i = 0; i < this->loaders.Size(); i++)
    {
        const Ptr<ResourceLoader>& loader = this->loaders[i];
        loader->DiscardByTag(tag);
    }
}

//------------------------------------------------------------------------------
/**
*/
bool
ResourceServer::HasPendingResources()
{
    IndexT i;
    for (i = 0; i < this->loaders.Size(); i++)
    {
        const Ptr<ResourceLoader>& loader = this->loaders[i];
        if (loader->IsA(ResourceLoader::RTTI))
        {
            const Ptr<ResourceLoader>& pool = loader.cast<ResourceLoader>();
            if (!pool->pendingLoads.IsEmpty())
                return true;
        }
    }
    return false;
}

//------------------------------------------------------------------------------
/**
*/
Core::Rtti*
ResourceServer::GetType(const Resources::ResourceId id)
{
    // get id of loader
    const Ids::Id8 loaderid = id.loaderIndex;

    // get resource loader by extension
    n_assert(this->loaders.Size() > loaderid);
    const Ptr<ResourceLoader>& loader = this->loaders[loaderid];
    return loader->GetRtti();
}

//------------------------------------------------------------------------------
/**
*/
void 
ResourceServer::WaitForLoaderThread()
{
    for (const Ptr<ResourceLoader>& loader : this->loaders)
    {
        loader->streamerThread->Wait();
    }
}

} // namespace Resources
