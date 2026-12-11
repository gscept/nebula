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

//------------------------------------------------------------------------------
/**
    Read an integer console variable by name. Returns defaultValue if there is no such variable.
*/
NEBULA_EXPORT int CVarGetInt(const char* name, int defaultValue);

//------------------------------------------------------------------------------
/**
    Read a float console variable by name. Returns defaultValue if there is no such variable.
*/
NEBULA_EXPORT float CVarGetFloat(const char* name, float defaultValue);

//------------------------------------------------------------------------------
/**
    Read a string console variable by name into buffer as UTF-8 with a terminating zero. Returns the length
    the value needs without the zero, which can be more than the buffer holds; the caller then asks again
    with a bigger one. Returns 0 if there is no such variable.
*/
NEBULA_EXPORT int CVarGetString(const char* name, char* buffer, int bufferSize);

} // namespace Api

} // namespace Scripting
