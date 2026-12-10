#pragma once
//------------------------------------------------------------------------------
/**
    A curve resource is one loaded curve: the curve itself and the samples baked from it.

    The curve is read straight from the file's bytes when it is loaded, and the samples are made
    then, so what a game asks the curve for afterwards never walks the file again.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "core/types.h"
#include "resources/resourceid.h"
#include "ids/id.h"
#include "ids/idallocator.h"
#include "io/uri.h"
#include "util/blob.h"
#include "util/string.h"
#include "curves/curve.h"

namespace Curves
{

RESOURCE_ID_TYPE(CurveResourceId);

enum
{
    CurveResource_Curve
};

typedef Ids::IdAllocatorSafe<
    0xFFFF,
    Curve
> CurveResourceAllocator;
extern CurveResourceAllocator curveResourceAllocator;

/// the curve a loaded curve resource holds. The id has to be a curve that is loaded
const Curve& CurveResourceGetCurve(const CurveResourceId id);

/// make the curve from the bytes of a curve file. Returns false and says why for bytes that are not a curve
bool CurveSetup(Curve& out, const void* buffer, SizeT size, Util::String& outError);
/// the curve as the bytes of a curve file, with the format's identifier in front of them
Util::Blob CurveSerialize(const Curve& curve);
/// read a curve file. Returns false and says why when the file is not there, or is not a curve
bool LoadCurveFile(const IO::URI& file, Curve& out, Util::String& outError);
/// write a curve file. Returns false and says why when the file cannot be written
bool SaveCurveFile(const IO::URI& file, const Curve& curve, Util::String& outError);

} // namespace Curves
