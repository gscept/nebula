//------------------------------------------------------------------------------
//  @file curvesystem.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "curvesystem.h"
#include "curveloader.h"
#include "curveresource.h"
#include "resources/resourceserver.h"
#include "io/path.h"
#include "io/assignregistry.h"

namespace Curves
{

static Ptr<Curves::CurveLoader> curveLoader;

//------------------------------------------------------------------------------
/**
*/
void
Setup()
{
    if (Resources::ResourceServer::Instance() == nullptr)
    {
        n_warning("Curves::Setup(): the resource server is not open, curves cannot be loaded by name\n");
        return;
    }
    if (curveLoader.isvalid())
    {
        return;
    }

    curveLoader = Curves::CurveLoader::Create();
    curveLoader->Setup();

    // One loader answers both extensions. The file a tool writes and the file a game loads are the
    // same format, so a curve only has to be copied into the export folder to be used
    Resources::ResourceServer::Instance()->RegisterStreamLoader("ncurve", curveLoader);
    IO::Path::AddExportMapping("curve", "ncurve");
    IO::AssignRegistry::Instance()->SetAssign(IO::Assign("curve", "export:curves"));
}

//------------------------------------------------------------------------------
/**
*/
void
Discard()
{
    if (curveLoader.isvalid())
    {
        curveLoader->Discard();
        curveLoader = nullptr;
    }
}

//------------------------------------------------------------------------------
/**
*/
Resources::ResourceId
CreateCurve(const IO::Path& curveFile, const Util::StringAtom& tag)
{
    return Resources::CreateResource(curveFile, tag, nullptr, nullptr, {});
}

} // namespace Curves
