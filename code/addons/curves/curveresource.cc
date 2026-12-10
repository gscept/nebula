//------------------------------------------------------------------------------
//  @file curveresource.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "curveresource.h"
#include "flat/curves/curveresource.h"
#include "flatbuffers/flatbuffers.h"
#include "io/ioserver.h"
#include "io/stream.h"

namespace Curves
{

CurveResourceAllocator curveResourceAllocator;

//------------------------------------------------------------------------------
/**
*/
const Curve&
CurveResourceGetCurve(const CurveResourceId id)
{
    return curveResourceAllocator.Get<CurveResource_Curve>(id.id);
}

//------------------------------------------------------------------------------
/**
    The file's bytes are read where they are, so nothing is copied out of them. What the runtime
    reads later is the sample table the curve is baked into here, once.
*/
bool
CurveSetup(Curve& out, const void* buffer, SizeT size, Util::String& outError)
{
    const uint8_t* data = static_cast<const uint8_t*>(buffer);
    if (size < 8 || !Curves::CurveResourceBufferHasIdentifier(data))
    {
        outError = "not a curve";
        return false;
    }
    flatbuffers::Verifier verifier(data, size);
    if (!Curves::VerifyCurveResourceBuffer(verifier))
    {
        outError = "the curve is damaged";
        return false;
    }

    const Curves::CurveResource* resource = Curves::GetCurveResource(data);

    out = Curve();
    if (resource->name() != nullptr)
    {
        out.SetName(resource->name()->c_str());
    }
    out.SetBakeResolution(resource->bake_resolution());
    out.SetDomain(resource->domain_min(), resource->domain_max());
    out.SetValueRange(resource->value_min(), resource->value_max());

    if (resource->points() == nullptr)
    {
        return true;
    }
    Util::Array<CurvePoint> points;
    for (const CurvePoint* point : *resource->points())
    {
        points.Append(*point);
    }
    out.SetPoints(points);
    return true;
}

//------------------------------------------------------------------------------
/**
    The points are written in the order the curve keeps them, which is the order they come along
    the domain, so a file can be read back without sorting anything.
*/
Util::Blob
CurveSerialize(const Curve& curve)
{
    Util::Array<CurvePoint> points;
    for (IndexT i = 0; i < (IndexT)curve.GetNumPoints(); i++)
    {
        points.Append(curve.GetPoint(i));
    }

    flatbuffers::FlatBufferBuilder builder(1024);
    const auto name = curve.GetName().IsEmpty() ? 0 : builder.CreateString(curve.GetName().AsCharPtr());
    const auto pointsVector = points.Size() > 0
        ? builder.CreateVectorOfStructs(&points[0], points.Size())
        : 0;

    Curves::CurveResourceBuilder curveBuilder(builder);
    curveBuilder.add_name(name);
    curveBuilder.add_domain_min(curve.GetDomainMin());
    curveBuilder.add_domain_max(curve.GetDomainMax());
    curveBuilder.add_value_min(curve.GetValueMin());
    curveBuilder.add_value_max(curve.GetValueMax());
    curveBuilder.add_bake_resolution(curve.GetBakeResolution());
    curveBuilder.add_points(pointsVector);
    // the file says what it is, so a file that is not a curve is turned away when it is read
    Curves::FinishCurveResourceBuffer(builder, curveBuilder.Finish());

    return Util::Blob(builder.GetBufferPointer(), builder.GetSize());
}

//------------------------------------------------------------------------------
/**
*/
bool
LoadCurveFile(const IO::URI& file, Curve& out, Util::String& outError)
{
    Ptr<IO::Stream> stream = IO::CreateStream(file);
    if (stream.isvalid())
    {
        stream->SetAccessMode(IO::Stream::AccessMode::ReadAccess);
    }
    if (!stream.isvalid() || !stream->Open())
    {
        outError.Format("could not read '%s'", file.LocalPath().AsCharPtr());
        return false;
    }

    const void* data = stream->MemoryMap();
    const SizeT size = (SizeT)stream->GetSize();
    const bool loaded = CurveSetup(out, data, size, outError);
    stream->MemoryUnmap();
    stream->Close();

    if (!loaded)
    {
        const Util::String reason = outError;
        outError.Format("%s: '%s'", reason.AsCharPtr(), file.LocalPath().AsCharPtr());
    }
    return loaded;
}

//------------------------------------------------------------------------------
/**
*/
bool
SaveCurveFile(const IO::URI& file, const Curve& curve, Util::String& outError)
{
    const Util::Blob data = CurveSerialize(curve);

    // the folder the file belongs to is made when it is not there, so the first save into an export
    // folder does not fail just because nothing was ever written there before
    IO::EnsureDirectoriesForFile(file);

    Ptr<IO::Stream> stream = IO::CreateStream(file);
    if (stream.isvalid())
    {
        stream->SetAccessMode(IO::Stream::AccessMode::WriteAccess);
    }
    if (!stream.isvalid() || !stream->Open())
    {
        outError.Format("could not write '%s'", file.LocalPath().AsCharPtr());
        return false;
    }
    stream->Write(data.GetPtr(), (SizeT)data.Size());
    stream->Close();
    return true;
}

} // namespace Curves
