#pragma once
//------------------------------------------------------------------------------
/**
    Wiring a project needs before it can ask for curves by name.

    Curve files are asked for with URNs in the curve namespace: `folder:file:curve` becomes
    `curve:folder/file.ncurve`, which the resource server reads with the curve loader.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "resources/resourceid.h"
#include "io/path.h"
#include "util/stringatom.h"

namespace Curves
{

/// let the resource server read curve files, and give the curve namespace its extension and folder
void Setup();
/// let go of the curve loader this wiring added. Resources that are still in use keep their loader,
/// which the resource server holds on to
void Discard();
/// start loading a curve file. The answer is what the curve is asked for once the file is loaded
Resources::ResourceId CreateCurve(const IO::Path& curveFile, const Util::StringAtom& tag = Util::StringAtom());

} // namespace Curves
