//------------------------------------------------------------------------------
//  backend/rmluisysteminterface.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "render/stdneb.h"
#include "rmluisysteminterface.h"
#include "framesync/framesynctimer.h"
#include "core/debug.h"

namespace RmlUi
{

//------------------------------------------------------------------------------
/**
*/
double
RmlUiSystemInterface::GetElapsedTime()
{
    return FrameSync::FrameSyncTimer::Instance()->GetTime();
}

//------------------------------------------------------------------------------
/**
*/
bool
RmlUiSystemInterface::LogMessage(Rml::Log::Type type, const Rml::String& message)
{
    switch (type)
    {
    case Rml::Log::LT_ERROR:
    case Rml::Log::LT_ASSERT:
        n_warning("[RmlUi] error: %s\n", message.c_str());
        break;
    case Rml::Log::LT_WARNING:
        n_warning("[RmlUi] %s\n", message.c_str());
        break;
    default:
        n_printf("[RmlUi] %s\n", message.c_str());
        break;
    }
    return true;
}

//------------------------------------------------------------------------------
/**
    Paths with a colon are absolute to nebula, either an assign (data:ui/x.rml)
    or a URN (folder:file:tex), and are passed on untouched. Everything else is
    relative to the document.
*/
void
RmlUiSystemInterface::JoinPath(Rml::String& translatedPath, const Rml::String& documentPath, const Rml::String& path)
{
    if (path.find(':') != Rml::String::npos)
    {
        translatedPath = path;
        return;
    }
    const size_t slash = documentPath.find_last_of("/\\");
    if (slash == Rml::String::npos)
    {
        translatedPath = path;
    }
    else
    {
        translatedPath = documentPath.substr(0, slash + 1) + path;
    }
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiSystemInterface::SetClipboardText(const Rml::String& text)
{
    this->clipboard = text.c_str();
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiSystemInterface::GetClipboardText(Rml::String& text)
{
    text = this->clipboard.AsCharPtr();
}

} // namespace RmlUi
