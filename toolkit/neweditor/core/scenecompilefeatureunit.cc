//------------------------------------------------------------------------------
//  @file scenecompilefeatureunit.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "neweditor/core/scenecompilefeatureunit.h"
#include "neweditor/core/scenecompile.h"
#include "appgame/gameapplication.h"
#include "io/assignregistry.h"

namespace Editor
{
__ImplementClass(Editor::SceneCompileFeatureUnit, 'ESCU', Game::FeatureUnit)

static IndexT sceneCompileLastFailures = -1;

//------------------------------------------------------------------------------
/**
    What the compile says, printed: a headless run has no console panel.
*/
static void
PrintCompileLog(LogMessageType, const Util::String& msg)
{
    n_printf("[compile] %s\n", msg.AsCharPtr());
}

//------------------------------------------------------------------------------
/**
*/
IndexT
SceneCompileFeatureUnit::GetLastFailures()
{
    return sceneCompileLastFailures;
}

//------------------------------------------------------------------------------
/**
    The compile runs on the app's first frame, when every game feature is attached and the script
    assembly has registered its scene extensions: a scene file is then read with exactly the same
    component types, and the same extension handlers, as a running game would use. The headless
    app has no editor host to name the project's folders, so the scene assigns are set here.
*/
void
SceneCompileFeatureUnit::OnBeginFrame()
{
    FeatureUnit::OnBeginFrame();

    if (this->done)
        return;
    this->done = true;

    if (IO::AssignRegistry::HasInstance() && IO::AssignRegistry::Instance()->IsValid())
    {
        if (!IO::AssignRegistry::Instance()->HasAssign("work"))
            IO::AssignRegistry::Instance()->SetAssign(IO::Assign("work", "root:work"));
        IO::AssignRegistry::Instance()->SetAssign(IO::Assign("scene", "work:scenes"));
    }

    const Util::String rootDir = this->GetCmdLineArgs().GetString("--compile-dir", "work:scenes");
    const bool force = this->GetCmdLineArgs().GetBoolFlag("--compile-force");

    // no console panel here: what the compile reports is printed as it comes
    const SceneCompileResult result =
        CompileSceneFiles(rootDir, force, nullptr, SceneCompileLog::FromFunction<&PrintCompileLog>());

    sceneCompileLastFailures = result.failed;
    App::GameApplication::Instance()->SetQuitRequested(true);
}

} // namespace Editor
