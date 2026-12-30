#pragma once
//------------------------------------------------------------------------------
/**
    @file screenshot.h

    The host renderer supplies screenshot capture to the editor without the
    editor needing to include a renderer API.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "core/ptr.h"
#include "http/httprequest.h"
#include "util/delegate.h"

namespace Editor
{

/// The host captures a screenshot and completes the deferred HTTP request.
using ScreenshotCapture = Util::Delegate<void(const Ptr<Http::HttpRequest>&)>;

} // namespace Editor
