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
    Set a float console variable by name. Returns false if there is no such variable.
*/
NEBULA_EXPORT bool CVarSetFloat(const char* name, float value);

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

//------------------------------------------------------------------------------
/**
    Ask the running application to quit at the end of the frame, the same request a window
    close makes. The game loop unwinds on its own, so feature units deactivate and the
    application shuts down through its own path rather than through a kill.
*/
NEBULA_EXPORT void AppRequestQuit();

//------------------------------------------------------------------------------
/**
    True once a quit has been requested, either through AppRequestQuit or the window close.
    The frame loop is still running when this first reads true, which is the last safe point
    for a game to finish its own business, like writing a save, before the shutdown begins.
*/
NEBULA_EXPORT bool AppQuitRequested();

} // namespace Api

} // namespace Scripting
