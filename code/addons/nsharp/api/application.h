#pragma once
//------------------------------------------------------------------------------
/**
    @file scripting/api/application.h

    Application level calls for scripts: paths.

    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "nsharp/nsconfig.h"

namespace Scripting
{

namespace Api
{

//------------------------------------------------------------------------------
/**
    Resolve the assigns of a path ("proj:work/data/tables/game.json") into a local file system path, written
    to buffer as UTF-8 with a terminating zero. Returns the length the path needs without the zero, which can
    be more than the buffer holds; the caller then asks again with a bigger one.
*/
NEBULA_EXPORT int IoResolvePath(const char* uri, char* buffer, int bufferSize);

//------------------------------------------------------------------------------
/**
    Set an integer console variable by name, for example r_debug. Returns false if there is no such variable.
*/
NEBULA_EXPORT bool CVarSetInt(const char* name, int value);

} // namespace Api

} // namespace Scripting
