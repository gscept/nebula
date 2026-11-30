//------------------------------------------------------------------------------
//  testrmlui/main.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "system/appentry.h"
#include "graphicsfeature/graphicsfeatureunit.h"
#include "appgame/gameapplication.h"
#include "rmluifeatureunit.h"
#if WITH_SCRIPT_TESTS
#include "nsharp/scriptfeatureunit.h"
#endif

ImplementNebulaApplication();

class RmlUiTestApplication : public App::GameApplication
{
private:
    /// setup game features
    void SetupGameFeatures() override
    {
        this->graphicsFeature = GraphicsFeature::GraphicsFeatureUnit::Create();
        this->graphicsFeature->SetCmdLineArgs(this->GetCmdLineArgs());
        this->gameServer->AttachGameFeature(this->graphicsFeature);

        this->testFeature = Tests::RmlUiFeatureUnit::Create();
        this->gameServer->AttachGameFeature(this->testFeature);

#if WITH_SCRIPT_TESTS
        // attached last, so the UI and the test player exist when the plugin loads
        this->scriptFeature = Scripting::ScriptFeatureUnit::Create();
        this->scriptFeature->SetScriptAssembly("bin:RmlUiScriptTests.dll");
        this->gameServer->AttachGameFeature(this->scriptFeature);
#endif
    }
    /// cleanup game features
    void CleanupGameFeatures() override
    {
#if WITH_SCRIPT_TESTS
        this->gameServer->RemoveGameFeature(this->scriptFeature);
        this->scriptFeature = nullptr;
#endif
        this->gameServer->RemoveGameFeature(this->testFeature);
        this->gameServer->RemoveGameFeature(this->graphicsFeature);
        this->testFeature = nullptr;
        this->graphicsFeature = nullptr;
    }

    Ptr<GraphicsFeature::GraphicsFeatureUnit> graphicsFeature;
    Ptr<Tests::RmlUiFeatureUnit> testFeature;
#if WITH_SCRIPT_TESTS
    Ptr<Scripting::ScriptFeatureUnit> scriptFeature;
#endif
};

//------------------------------------------------------------------------------
/**
*/
void
NebulaMain(const Util::CommandLineArgs& args)
{
    RmlUiTestApplication app;
    app.SetCompanyName("Individual contributors");
    app.SetAppTitle("RmlUi test");
    app.SetCmdLineArgs(args);
    if (!app.Open())
    {
        return;
    }
    app.Run();
    app.Close();
    Core::SysFunc::Exit(0);
}
