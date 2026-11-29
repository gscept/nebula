//------------------------------------------------------------------------------
//  testrmlui/main.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "system/appentry.h"
#include "graphicsfeature/graphicsfeatureunit.h"
#include "appgame/gameapplication.h"
#include "rmluifeatureunit.h"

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
    }
    /// cleanup game features
    void CleanupGameFeatures() override
    {
        this->gameServer->RemoveGameFeature(this->testFeature);
        this->gameServer->RemoveGameFeature(this->graphicsFeature);
        this->testFeature = nullptr;
        this->graphicsFeature = nullptr;
    }

    Ptr<GraphicsFeature::GraphicsFeatureUnit> graphicsFeature;
    Ptr<Tests::RmlUiFeatureUnit> testFeature;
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
        return;
    app.Run();
    app.Close();
    Core::SysFunc::Exit(0);
}
