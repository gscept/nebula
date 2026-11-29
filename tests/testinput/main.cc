//------------------------------------------------------------------------------
//  @file testinput/main.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "stdneb.h"
#include "core/coreserver.h"
#include "core/sysfunc.h"
#include "io/ioserver.h"
#include "testbase/testrunner.h"

#include "actionmaptest.h"

using namespace Core;
using namespace Test;

int
__cdecl main(int argc, const char** argv)
{
    // create Nebula runtime
    Ptr<CoreServer> coreServer = CoreServer::Create();
    coreServer->SetAppName(Util::StringAtom("Nebula Input Tests"));
    coreServer->Open();

    // The keymap file the test writes is read through an assign URI, so the assign registry has to be
    // open before the test runs
    IO::StartupFilesystem({});

    n_printf("NEBULA INPUT TESTS\n");
    n_printf("========================\n");

    Util::CommandLineArgs args = Util::CommandLineArgs(argc, argv);

    // setup and run test runner
    Ptr<TestRunner> testRunner = TestRunner::Create();
    testRunner->ParseCommandLineArgs(args);
    testRunner->AttachTestCase(ActionMapTest::Create());

    bool result = testRunner->Run();

    testRunner = nullptr;

    coreServer->Close();
    coreServer = nullptr;

    // The filesystem has to be shut down before the process exits. The IO state is a static, and its
    // destructor releases the objects it holds after the statics it guards are already gone
    IO::ShutdownFilesystem();

    Core::SysFunc::Exit(result ? 0 : -1);
    return 0;
}
