//------------------------------------------------------------------------------
//  application.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "application.h"
#include "io/assignregistry.h"
#include "io/uri.h"
#include "core/cvar.h"
#include "appgame/gameapplication.h"

namespace Scripting
{
namespace Api
{

//------------------------------------------------------------------------------
/**
*/
int
IoResolvePath(const char* uri, char* buffer, int bufferSize)
{
    if (uri == nullptr)
        return 0;

    const Util::String path = IO::AssignRegistry::Instance()->ResolveAssigns(IO::URI(uri)).LocalPath();
    const int length = path.Length();
    if (buffer != nullptr && bufferSize > 0)
    {
        const int copy = length < bufferSize - 1 ? length : bufferSize - 1;
        Memory::Copy(path.AsCharPtr(), buffer, copy);
        buffer[copy] = 0;
    }
    return length;
}

//------------------------------------------------------------------------------
/**
*/
bool
CVarSetInt(const char* name, int value)
{
    if (name == nullptr)
        return false;
    Core::CVar* cvar = Core::CVarGet(name);
    if (cvar == nullptr)
        return false;
    Core::CVarWriteInt(cvar, value);
    return true;
}

//------------------------------------------------------------------------------
/**
*/
bool
CVarSetFloat(const char* name, float value)
{
    if (name == nullptr)
        return false;
    Core::CVar* cvar = Core::CVarGet(name);
    if (cvar == nullptr)
        return false;
    Core::CVarWriteFloat(cvar, value);
    return true;
}

//------------------------------------------------------------------------------
/**
*/
int
CVarGetInt(const char* name, int defaultValue)
{
    if (name == nullptr)
        return defaultValue;
    Core::CVar* cvar = Core::CVarGet(name);
    if (cvar == nullptr)
        return defaultValue;
    return Core::CVarReadInt(cvar);
}

//------------------------------------------------------------------------------
/**
*/
float
CVarGetFloat(const char* name, float defaultValue)
{
    if (name == nullptr)
        return defaultValue;
    Core::CVar* cvar = Core::CVarGet(name);
    if (cvar == nullptr)
        return defaultValue;
    return Core::CVarReadFloat(cvar);
}

//------------------------------------------------------------------------------
/**
*/
int
CVarGetString(const char* name, char* buffer, int bufferSize)
{
    if (name == nullptr)
        return 0;
    Core::CVar* cvar = Core::CVarGet(name);
    if (cvar == nullptr)
        return 0;
    const char* value = Core::CVarReadString(cvar);
    const Util::String text(value);
    const int length = text.Length();
    if (buffer != nullptr && bufferSize > 0)
    {
        const int copy = length < bufferSize - 1 ? length : bufferSize - 1;
        Memory::Copy(text.AsCharPtr(), buffer, copy);
        buffer[copy] = 0;
    }
    return length;
}

//------------------------------------------------------------------------------
/**
*/
void
AppRequestQuit()
{
    if (App::GameApplication::HasInstance())
        App::GameApplication::Instance()->SetQuitRequested(true);
}

//------------------------------------------------------------------------------
/**
*/
bool
AppQuitRequested()
{
    return App::GameApplication::HasInstance() && App::GameApplication::Instance()->IsQuitRequested();
}

} // namespace Api
} // namespace Scripting
