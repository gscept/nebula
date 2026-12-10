//------------------------------------------------------------------------------
//  @file curveloader.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "curveloader.h"
#include "curveresource.h"
#include "resources/resourceserver.h"

namespace Curves
{

__ImplementClass(CurveLoader, 'CURL', Resources::ResourceLoader)

//------------------------------------------------------------------------------
/**
    The curve is baked while the file is still mapped, so what the samples are made from does not
    outlive this call.
*/
Resources::ResourceLoader::ResourceInitOutput
CurveLoader::InitializeResource(const ResourceLoadJob& job, const Ptr<IO::Stream>& stream)
{
    Resources::ResourceLoader::ResourceInitOutput ret;
    const void* data = stream->MemoryMap();
    const SizeT size = (SizeT)stream->GetSize();

    Curve curve;
    Util::String error;
    const bool loaded = CurveSetup(curve, data, size, error);
    stream->MemoryUnmap();
    if (!loaded)
    {
        n_warning("CurveLoader: '%s' is %s\n", stream->GetURI().AsString().AsCharPtr(), error.AsCharPtr());
        return ret;
    }

    CurveResourceId id = curveResourceAllocator.Alloc();
    curveResourceAllocator.Set<CurveResource_Curve>(id.id, curve);
    ret.id = id;
    return ret;
}

//------------------------------------------------------------------------------
/**
    The curve stays in the same slot, so everything that holds the resource keeps working. A curve
    is read on the thread that runs the game and never moved between frames, so filling the slot
    again is enough here.
*/
Resources::ResourceLoader::ResourceInitOutput
CurveLoader::ReinitializeResource(const ResourceLoadJob& job, const Ptr<IO::Stream>& stream)
{
    Resources::ResourceLoader::ResourceInitOutput ret;
    ret.id = job.id.resource;

    const void* data = stream->MemoryMap();
    const SizeT size = (SizeT)stream->GetSize();

    Curve curve;
    Util::String error;
    if (CurveSetup(curve, data, size, error))
    {
        const CurveResourceId id = CurveResourceId(job.id);
        curveResourceAllocator.Set<CurveResource_Curve>(id.id, curve);
    }
    else
    {
        n_warning("CurveLoader: '%s' is %s, the curve stays as it was\n", stream->GetURI().AsString().AsCharPtr(), error.AsCharPtr());
    }

    stream->MemoryUnmap();
    return ret;
}

//------------------------------------------------------------------------------
/**
*/
void
CurveLoader::Unload(const Resources::ResourceId id)
{
    curveResourceAllocator.Dealloc(CurveResourceId(id).id);
}

} // namespace Curves
