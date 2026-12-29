//------------------------------------------------------------------------------
//  gameapplication.cc
//  (C) 2007 Radon Labs GmbH
//  (C) 2013-2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------

#include "appgame/gameapplication.h"

#include "core/sysfunc.h"
#include "options.h"
#include "core/debug/corepagehandler.h"
#include "core/debug/cvarpagehandler.h"
#include "threading/debug/threadpagehandler.h"
#include "memory/debug/memorypagehandler.h"
#include "io/debug/iopagehandler.h"
#include "io/logfileconsolehandler.h"
#include "io/projectlocator.h"
#include "io/debug/consolepagehandler.h"
#include "messaging/messagecallbackhandler.h"
#include "system/nebulasettings.h"
#include "io/fswrapper.h"
#include "jobs2/jobs2.h"
#include "input/inputserver.h"
#include "basegamefeature/basegamefeatureunit.h"
#include "game/debug/gamepagehandler.h"
#include "nflatbuffer/flatbufferinterface.h"
#include "profiling/profiling.h"

namespace App
{
__ImplementSingleton(App::GameApplication);
IndexT GameApplication::FrameIndex = 1;
bool GameApplication::editorEnabled = false;

using namespace Util;
using namespace Core;
using namespace IO;
using namespace Http;
using namespace Debug;

//------------------------------------------------------------------------------
/**
*/
GameApplication::GameApplication() :
#if __NEBULA_HTTP__
    defaultTcpPort(2100),
#endif
    quitRequested(false),
    exitHandler(this)
{
    __ConstructSingleton;
}

//------------------------------------------------------------------------------
/**
*/
GameApplication::~GameApplication()
{
    n_assert(!this->IsOpen());
    __DestructSingleton;
}

//------------------------------------------------------------------------------
/**
*/
bool
GameApplication::Open()
{
    n_assert(!this->IsOpen());
    if (Application::Open())
    {
        // setup from cmd line args
        this->SetupAppFromCmdLineArgs();

        // setup basic Nebula runtime system
        this->coreServer = CoreServer::Create();
        this->coreServer->SetCompanyName(Application::Instance()->GetCompanyName());
        this->coreServer->SetAppName(Application::Instance()->GetAppTitle());

        Util::String root = IO::FSWrapper::GetHomeDirectory();

#if PUBLIC_BUILD
        if(System::NebulaSettings::Exists(Application::Instance()->GetCompanyName(),Application::Instance()->GetAppTitle(),"path"))
        {
            root = System::NebulaSettings::ReadString(Application::Instance()->GetCompanyName(),Application::Instance()->GetAppTitle(),"path");
        }
#else
        Util::String toolkitRoot = IO::ProjectLocator::GetToolkitRoot();
        if (!toolkitRoot.IsEmpty())
        {
            this->coreServer->SetToolDirectory(toolkitRoot);
        }
#endif
        this->coreServer->SetRootDirectory(root);
        this->coreServer->Open();

        // setup game content server
        this->gameContentServer = GameContentServer::Create();
        this->gameContentServer->SetTitle(this->GetAppTitle());
        this->gameContentServer->SetTitleId(this->GetAppID());
        this->gameContentServer->SetVersion(this->GetAppVersion());
        this->gameContentServer->Setup();

        // setup io subsystem
        IO::StartupFilesystem({});
        IO::MountStandardArchives();
#ifdef HAS_EMBEDDED_EXPORT
        IO::MountEmbeddedArchive("embed:///export");
#endif
        this->ioInterface = IoInterface::Create();
        this->ioInterface->Open();

        Flat::FlatbufferInterface::Init();

        //Options::InitOptions();

        Jobs2::JobSystemInitInfo jobSystemInfo;
        jobSystemInfo.numThreads = System::NumCpuCores;
        jobSystemInfo.name = "JobSystem";
        jobSystemInfo.scratchMemorySize = 16_MB;
        Jobs2::JobSystemInit(jobSystemInfo);

        this->resourceServer = Resources::ResourceServer::Create();
        this->resourceServer->Open();


#if NEBULA_ENABLE_PROFILING
        Profiling::ProfilingRegisterThread(15);
#endif

        // attach a log file console handler
#if __WIN32__
        Ptr<LogFileConsoleHandler> logFileHandler = LogFileConsoleHandler::Create();
        Console::Instance()->AttachHandler(logFileHandler.upcast<ConsoleHandler>());
#endif

#if __NEBULA_HTTP__
        // setup http subsystem
        this->httpInterface = Http::HttpInterface::Create();
        this->httpInterface->SetTcpPort((ushort)this->GetCmdLineArgs().GetInt("-httpport", this->defaultTcpPort));
        this->httpInterface->SetHostName(this->GetCmdLineArgs().GetString("-httphost", "127.0.0.1"));
        this->httpInterface->Open();
        this->httpServerProxy = Http::HttpServerProxy::Create();
        this->httpServerProxy->Open();
        this->httpServerProxy->AttachRequestHandler(Debug::CorePageHandler::Create());
        this->httpServerProxy->AttachRequestHandler(Debug::CVarPageHandler::Create());
        this->httpServerProxy->AttachRequestHandler(Debug::ThreadPageHandler::Create());
        this->httpServerProxy->AttachRequestHandler(Debug::MemoryPageHandler::Create());
        this->httpServerProxy->AttachRequestHandler(Debug::ConsolePageHandler::Create());
        this->httpServerProxy->AttachRequestHandler(Debug::IoPageHandler::Create());
        this->httpServerProxy->AttachRequestHandler(Debug::GamePageHandler::Create());

        // setup debug subsystem
        this->debugInterface = DebugInterface::Create();
        this->debugInterface->Open();
#endif

        // create our game server and open it
        this->gameServer = Game::GameServer::Create();
        this->gameServer->SetCmdLineArgs(this->GetCmdLineArgs());

        // always attach the base game feature
        this->baseGameFeature = BaseGameFeature::BaseGameFeatureUnit::Create();
        this->gameServer->AttachGameFeature(this->baseGameFeature);

        // create and add new game features
        this->SetupGameFeatures();
        // open the game server
        this->gameServer->Open();
        // start the game
        this->gameServer->Start();
        // setup profiling stuff
        _setup_grouped_timer(GameApplicationFrameTimeAll, "Game Subsystem");


        return true;
    }
    return false;
}

//------------------------------------------------------------------------------
/**
*/
void
GameApplication::Close()
{
    n_assert(this->IsOpen());

    //_discard_timer(GameApplicationFrameTimeAll);

    // shutdown basic Nebula runtime
    this->gameServer->Stop();
    this->gameServer->CleanupWorld(Game::GetWorld(WORLD_DEFAULT));

    this->resourceServer->StopResourceLoading();

    this->gameServer->Close();

    this->CleanupGameFeatures();
    this->gameServer->RemoveGameFeature(this->baseGameFeature);
    this->baseGameFeature = nullptr;

    this->gameServer = nullptr;

    this->gameContentServer->Discard();
    this->gameContentServer = nullptr;

    this->resourceServer->Close();
    this->resourceServer = nullptr;

#if __NEBULA_HTTP__
    this->debugInterface->Close();
    this->debugInterface = nullptr;

    this->httpServerProxy->Close();
    this->httpServerProxy = nullptr;
    this->httpInterface->Close();
    this->httpInterface = nullptr;
#endif

    this->ioInterface->Close();
    this->ioInterface = nullptr;
    IO::ShutdownFilesystem();

    this->coreServer->Close();
    this->coreServer = nullptr;

    Jobs2::JobSystemUninit();

    Application::Close();
}




//------------------------------------------------------------------------------
/**
    Run the application. This method will return when the application wishes
    to exit.
*/
void
GameApplication::Run()
{
    while (!this->IsQuitRequested())
    {
        this->StepFrame();
    }
}

//------------------------------------------------------------------------------
/**
*/
void
GameApplication::SetQuitRequested(bool b)
{
    this->quitRequested = b;
}

//------------------------------------------------------------------------------
/**
*/
bool
GameApplication::IsQuitRequested() const
{
    if (this->quitRequested)
        return true;

    if (Input::InputServer::HasInstance())
        return Input::InputServer::Instance()->IsQuitRequested();

    return false;
}

//------------------------------------------------------------------------------
/**
*/
void
GameApplication::StepFrame()
{
    _start_timer(GameApplicationFrameTimeAll);

#if NEBULA_ENABLE_PROFILING
    Profiling::ProfilingNewFrame();
#endif

#if __NEBULA_HTTP__
    this->httpServerProxy->HandlePendingRequests();
#endif

    N_SCOPE(StepFrame, Game)

    Jobs2::JobNewFrame();

    // trigger core server
    this->coreServer->Trigger();

    // update resources
    this->resourceServer->Update(GameApplication::FrameIndex);

    // trigger beginning of frame for feature units
    this->gameServer->OnBeginFrame();

    // trigger frame for feature units
    this->gameServer->OnFrame();

    // call the app's Run() method
    Application::Run();

    // trigger end of frame for feature units
    this->gameServer->OnEndFrame();

    GameApplication::FrameIndex++;

    _stop_timer(GameApplicationFrameTimeAll);
}

//------------------------------------------------------------------------------
/**
    Setup new game features which should be used by this application.
    Overwride for all features which have to be used.

    Make sure that features are setup ONLY in this method, since other
    systems might not expect otherwise.
*/
void
GameApplication::SetupGameFeatures()
{
    // create any features in derived class
}

//------------------------------------------------------------------------------
/**
    Cleanup all added game features
*/
void
GameApplication::CleanupGameFeatures()
{
    // cleanup your features in derived class
}

//------------------------------------------------------------------------------
/**
*/
void
GameApplication::SetupAppFromCmdLineArgs()
{
    // allow rename of application
    const Util::CommandLineArgs& args = this->GetCmdLineArgs();
    if (args.HasArg("-appname"))
    {
        this->SetAppTitle(args.GetString("-appname"));
    }
    //editorEnabled = args.GetBoolFlag("-editor");
}

} // namespace App
