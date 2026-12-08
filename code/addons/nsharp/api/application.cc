//------------------------------------------------------------------------------
//  application.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "application.h"
#include "io/assignregistry.h"
#include "io/uri.h"
#include "core/cvar.h"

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

} // namespace Api
} // namespace Scripting
