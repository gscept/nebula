#pragma once
//------------------------------------------------------------------------------
/**
    @class Debug::CVarPageHandler

    Http request handler for the Core::CVar system.

    Lists every console variable that exists, with its type, current value,
    whether it has been written to since it was created, and its description.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "http/httprequesthandler.h"
#include "core/cvar.h"

//------------------------------------------------------------------------------
namespace Debug
{
class CVarPageHandler : public Http::HttpRequestHandler
{
    __DeclareClass(CVarPageHandler);
public:
    /// constructor
    CVarPageHandler();
    /// handle a http request
    virtual void HandleRequest(const Ptr<Http::HttpRequest>& request);

private:
    /// write a cvars current value as text, formatted by its type
    static Util::String CVarValueAsString(Core::CVar* cVar);
};

} // namespace Debug
//------------------------------------------------------------------------------
