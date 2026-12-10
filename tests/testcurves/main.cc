//------------------------------------------------------------------------------
//  testcurves/main.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "stdneb.h"
#include "foundation.h"
#include "core/coreserver.h"
#include "io/ioserver.h"
#include "testbase/testrunner.h"
#include "curvetest.h"

using namespace Core;
using namespace Test;

int main(int argc, char** argv)
{
    // create Nebula runtime
    Ptr<CoreServer> coreServer = CoreServer::Create();
    coreServer->SetAppName("Nebula Curve Tests");
    coreServer->Open();

    // the curve file helpers ask for files with URNs, which needs the assigns the file system keeps
    IO::StartupFilesystem({});

    n_printf("NEBULA CURVE TESTS\n");
    n_printf("========================\n");

    // setup and run test runner
    Ptr<TestRunner> testRunner = TestRunner::Create();
    testRunner->AttachTestCase(CurveTest::Create());
    bool result = testRunner->Run();

    coreServer->Close();
    testRunner = nullptr;
    IO::ShutdownFilesystem();
    coreServer = nullptr;

    Core::SysFunc::Exit(result ? 0 : -1);
}
