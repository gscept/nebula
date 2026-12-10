//------------------------------------------------------------------------------
//  testgame/main.cc
//  (C) 2017 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "stdneb.h"
#include "system/appentry.h"
#include "testbase/testrunner.h"
#include "appgame/gameapplication.h"
#include "nsharp/scriptfeatureunit.h"

// generated components
#include "components/nsharpcomponents.h"

// tests
#include "nsharptest.h"

ImplementNebulaApplication();

using namespace Core;
using namespace Test;

class GameAppTest : public App::GameApplication
{
private:
    /// setup game features
    void
    SetupGameFeatures() override
    {
        scriptFeature = Scripting::ScriptFeatureUnit::Create();

        // The managed tests read and write these components through the component api, which
        // requires them to be registered in the attribute registry. All of them are registered,
        // because the layout test walks every component type the plugin has and compares it against
        // the registry, and a type that is not registered has nothing to compare
        scriptFeature->RegisterComponentType<Test::TestResource>();
        scriptFeature->RegisterComponentType<Test::TestVec4>();
        scriptFeature->RegisterComponentType<Test::TestStruct>();
        scriptFeature->RegisterComponentType<Test::TestHealth>();
        scriptFeature->RegisterComponentType<Test::TestFlags>();
        scriptFeature->RegisterComponentType<Test::TestAtom>();
        scriptFeature->RegisterComponentType<Test::TestCurve>();
        scriptFeature->RegisterComponentType<Test::MyFlag>();
        scriptFeature->RegisterComponentType<Test::TestEmptyStruct>();

        scriptFeature->SetScriptAssembly("bin:NSharpTests.dll");
        Game::GameServer::Instance()->AttachGameFeature(scriptFeature);
    }

    /// cleanup game features
    void
    CleanupGameFeatures() override
    {
        Game::GameServer::Instance()->RemoveGameFeature(scriptFeature);
        scriptFeature = nullptr;
    }

    Ptr<Scripting::ScriptFeatureUnit> scriptFeature;
};

//------------------------------------------------------------------------------
/**
*/
void
NebulaMain(const Util::CommandLineArgs& args)
{
    GameAppTest gameApp;
    gameApp.SetCompanyName("Test Company");
    gameApp.SetAppTitle("NEBULA NSHARP-TESTS");

    if (!gameApp.Open())
    {
        n_printf("Aborting game system test due to unrecoverable error...\n");
        return;
    }

    n_printf("NEBULA NSHARP-TESTS\n");
    n_printf("========================\n");

    Ptr<TestRunner> testRunner = TestRunner::Create();
    Ptr<NSharpTest> test = NSharpTest::Create();
    test->StepFrame = [&gameApp]() { gameApp.StepFrame(); };
    testRunner->AttachTestCase(test);

    bool result = testRunner->Run();

    testRunner = nullptr;

    gameApp.Close();

    Core::SysFunc::Exit(result ? 0 : -1);
}
