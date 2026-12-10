//------------------------------------------------------------------------------
//  @file nsharp/scriptfeatureunit.cc
//  @copyright (C) 2023 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "application/stdneb.h"
#include "scriptfeatureunit.h"
#include "nsharpserver.h"
#include "io/filewatcher.h"
#include "game/gameserver.h"
#include "game/frameevent.h"
#include "coreclr_delegates.h"
#include "propertyextension.h"
#include "memoryprofile.h"
#include "io/ioserver.h"
#include "io/jsonreader.h"
#include "io/textreader.h"
#if WITH_NEBULA_EDITOR
#include "editor/scripteditor.h"
#endif

namespace Scripting
{
__ImplementClass(Scripting::ScriptFeatureUnit, 'SCFU', Game::FeatureUnit);
__ImplementSingleton(ScriptFeatureUnit);

// Managed entry points that take a blittable argument. The pointers are resolved once at activation
// and cached here, which keeps the per-frame flush from doing a dictionary lookup.
typedef int(CORECLR_DELEGATE_CALLTYPE* FlushEntityCreateQueueFn)(void*, int);
typedef int(CORECLR_DELEGATE_CALLTYPE* CollectGarbageFn)(uint32_t);
typedef int(CORECLR_DELEGATE_CALLTYPE* ClearWorldFn)(uint32_t);
typedef int(CORECLR_DELEGATE_CALLTYPE* DeactivateWorldPropertiesFn)(uint32_t);

//------------------------------------------------------------------------------
/**
*/
ScriptFeatureUnit::ScriptFeatureUnit() :
    engineAssemblyPath("bin:NebulaEngine.dll"),
    mainEntry("NebulaEngine.AppEntry::Main()"),
    exitEntry("NebulaEngine.AppEntry::Exit()"),
    beginFrameEntry("NebulaEngine.AppEntry::OnBeginFrame()"),
    frameEntry("NebulaEngine.AppEntry::OnFrame()"),
    physicsFrameEntry("NebulaEngine.AppEntry::OnPhysicsFrame()"),
    endFrameEntry("NebulaEngine.AppEntry::OnEndFrame()"),
    reloadEntry("NebulaEngine.AppEntry::RequestReload()"),
    flushEntityCreateQueueEntry("NebulaEngine.AppEntry::FlushEntityCreateQueue()"),
    collectGarbageEntry("NebulaEngine.AppEntry::CollectGarbage()"),
    clearWorldEntry("NebulaEngine.AppEntry::ClearWorld()"),
    deactivateWorldPropertiesEntry("NebulaEngine.AppEntry::DeactivateWorldProperties()"),
    flushEntityCreates(nullptr),
    collectGarbage(nullptr),
    clearWorld(nullptr),
    deactivateWorldProperties(nullptr),
    compilePending(false)
{
    __ConstructSingleton;
}

//------------------------------------------------------------------------------
/**
*/
ScriptFeatureUnit::~ScriptFeatureUnit()
{
    __DestructSingleton;
}

//------------------------------------------------------------------------------
/**
*/
void
ScriptFeatureUnit::SetScriptAssembly(IO::URI const& path)
{
    this->assemblyPath = path;
}

//------------------------------------------------------------------------------
/**
*/
Scripting::AssemblyId
ScriptFeatureUnit::GetAssemblyId() const
{
    return this->engineAssemblyId;
}

//------------------------------------------------------------------------------
/**
    Native is the source of truth for entities, so a mirrored world is kept in sync by a callback
    rather than by walking the database. The walk here only seeds the queue with entities that
    already existed when the callback was registered, which is the case for entities authored by
    C++ before the script assembly is loaded, and for worlds that exist before a reload.
*/
void
ScriptFeatureUnit::RegisterWorld(Game::World* world)
{
    if (world == nullptr)
        return;

    Game::EntityCreatedCallback callback =
        Game::EntityCreatedCallback::FromMethod<ScriptFeatureUnit, &ScriptFeatureUnit::OnEntityCreated>(this);

    uint32_t worldId = world->GetWorldId();
    if (!this->worldEntityCounts.Contains(worldId))
        this->worldEntityCounts.Add(worldId, world->GetNumEntities());

    world->EnumerateEntities(callback);
    world->SetEntityCreatedCallback(callback);
}

//------------------------------------------------------------------------------
/**
    Called by every registered world when an entity instance is allocated in it. The entity id is
    blittable and carries its world id, so the queue can be flushed to the managed runtime with a
    single call.
*/
void
ScriptFeatureUnit::OnEntityCreated(Game::World* world, Game::Entity entity)
{
    this->entityCreateQueue.Append(uint64_t(entity));
}

//------------------------------------------------------------------------------
/**
*/
void
ScriptFeatureUnit::OnAttach()
{
    FeatureUnit::OnAttach();

#if WITH_NEBULA_EDITOR
    // The feature's own contribution. It is registered at attach, because the editor reads the
    // registry at open
    Scripting::RegisterEditorContributions();
#endif
}

//------------------------------------------------------------------------------
/**
*/
void
ScriptFeatureUnit::OnActivate()
{
    FeatureUnit::OnActivate();
    this->server = NSharpServer::Create();
    this->server->Open();

    if (this->assemblyPath.IsValid())
    {
        this->engineAssemblyId = this->server->LoadAssembly(this->engineAssemblyPath);
        if (this->engineAssemblyId == Scripting::AssemblyId::Invalid())
        {
            n_warning("Could not load the script engine assembly. Scripting is disabled for this run");
            return;
        }

        Util::String pluginPath = this->assemblyPath.GetHostAndLocalPath();
        this->reloadWatchPath = pluginPath.ExtractDirName();
        Util::String reloadFileName = pluginPath.ExtractFileName();

        if (IO::FileWatcher::HasInstance())
        {
            auto reloadFileFunc = [this, reloadFileName](IO::WatchEvent const& event)
            {
                if ((event.type == IO::Modified || event.type == IO::NameChange || event.type == IO::Created) &&
                    event.file == reloadFileName)
                    this->reloadQueue.Enqueue(this->assemblyPath.GetHostAndLocalPath());
            };

            // WatchFlags values are bit positions, so they have to be set as bits, not or'd
            // together as a mask.
            Util::BitField<8> watchFlags;
            watchFlags.SetBit(IO::WatchFlags::NameChanged);
            watchFlags.SetBit(IO::WatchFlags::SizeChanged);
            watchFlags.SetBit(IO::WatchFlags::Write);
            watchFlags.SetBit(IO::WatchFlags::Creation);

            IO::FileWatcher::Instance()->Watch(
                this->reloadWatchPath,
                false,
                watchFlags,
                reloadFileFunc
            );

#if !PUBLIC_BUILD
            this->SetupCompileOnSave(pluginPath);
#endif
        }

        this->flushEntityCreates = this->server->GetUnmanagedFuncPointer(this->engineAssemblyId, this->flushEntityCreateQueueEntry);
        this->collectGarbage = this->server->GetUnmanagedFuncPointer(this->engineAssemblyId, this->collectGarbageEntry);
        this->clearWorld = this->server->GetUnmanagedFuncPointer(this->engineAssemblyId, this->clearWorldEntry);
        this->deactivateWorldProperties = this->server->GetUnmanagedFuncPointer(this->engineAssemblyId, this->deactivateWorldPropertiesEntry);

        // Registered before the plugin is loaded, so the scene formats have the hook before anything the
        // plugin does can write a scene
        PropertySceneExtension::Register(this->server, this->engineAssemblyId);

        // The memory panel reads through these. They are resolved here rather than by the panel, because
        // the panel is not the only thing that can be open when the runtime is, and a panel has no business
        // resolving an entry point every frame
        MemoryProfile::Register(this->server, this->engineAssemblyId);

        // The managed physics phase runs inside the physics frame event rather than at the managed frame.
        // The managed frame events happen before the frame pipeline runs, so a property that reads a body
        // from OnFrame sees the step of the previous frame. PhysX only allows a body to be read after
        // fetchResults(). The callback sits after the poll
        // processors of that event, so a read here sees this step and a write is picked up by the next one.
        Game::FrameEvent* physicsEvent = Game::GetWorld(WORLD_DEFAULT)->GetFramePipeline().FindFrameEvent("OnPhysicsFrame"_atm);
        if (physicsEvent != nullptr)
        {
            physicsEvent->AddCallback(220, Game::PlayPhase, [](Game::World* world)
            {
                if (ScriptFeatureUnit::HasInstance())
                    ScriptFeatureUnit::Instance()->OnPhysicsFrame();
            });
        }

        // Worlds that already exist when the feature unit is attached are not reported by
        // OnWorldCreated, so mirror them here.
        for (uint32_t worldIndex = 0; worldIndex < Game::GameServer::MaxWorlds; worldIndex++)
        {
            this->RegisterWorld(Game::GameServer::Instance()->GetWorld(worldIndex));
        }

        int result = this->server->ExecUnmanagedCall(this->engineAssemblyId, this->mainEntry, pluginPath);

        if (result != 0)
        {
            n_warning("The script plugin did not load. Scripting is disabled for this run");
            this->engineAssemblyId = Scripting::AssemblyId::Invalid();
        }
    }
}

//------------------------------------------------------------------------------
/**
    The build writes <assembly>.build.json next to the assembly: the dotnet executable, the project, the
    configuration and the folders the sources are in. A packaged game has no such file, and then nothing
    is watched. The build is run with --no-dependencies, so the engine assemblies the running game has
    loaded are never written to, and with --no-restore, as the build that made the file has restored.
*/
void
ScriptFeatureUnit::SetupCompileOnSave(Util::String const& pluginPath)
{
    Util::String buildFile = pluginPath;
    buildFile.StripFileExtension();
    buildFile.Append(".build.json");
    if (!IO::FileExists(buildFile))
    {
        return;
    }

    Ptr<IO::JsonReader> reader = IO::JsonReader::Create();
    reader->SetStream(IO::CreateStream(buildFile));
    if (!reader->Open())
    {
        n_warning("[NSharp] Could not read '%s', C# sources are not compiled on save\n", buildFile.AsCharPtr());
        return;
    }

    Util::String project;
    Util::String configuration;
    Util::Array<Util::String> sources;
    reader->Get(this->compileExe, "dotnet");
    reader->Get(project, "project");
    reader->Get(configuration, "configuration");
    reader->Get(sources, "sources");
    reader->Close();

    if (this->compileExe.IsEmpty() || project.IsEmpty() || sources.IsEmpty())
    {
        n_warning("[NSharp] '%s' is incomplete, C# sources are not compiled on save\n", buildFile.AsCharPtr());
        return;
    }

    this->compileName = pluginPath.ExtractFileName();
    this->compileName.StripFileExtension();
    this->compileArgs = Util::String::Sprintf(
        "build \"%s\" --nologo --no-restore --no-dependencies -v:quiet -clp:NoSummary", project.AsCharPtr());
    if (configuration.IsValid())
    {
        this->compileArgs.Append(Util::String::Sprintf(" --configuration %s", configuration.AsCharPtr()));
    }

    auto sourceChanged = [this](IO::WatchEvent const& event)
    {
        if (event.file.CheckFileExtension("cs"))
        {
            this->changedSources.Enqueue(event.file);
        }
    };

    // An editor saves in place, or writes a new file and renames it over the old one
    Util::BitField<8> watchFlags;
    watchFlags.SetBit(IO::WatchFlags::NameChanged);
    watchFlags.SetBit(IO::WatchFlags::Write);
    watchFlags.SetBit(IO::WatchFlags::Creation);

    for (IndexT i = 0; i < sources.Size(); i++)
    {
        // The watcher keeps one watch per folder, and the folder of the assembly is watched for the reload
        if (sources[i] == this->reloadWatchPath || IO::FileWatcher::Instance()->IsWatched(sources[i]))
        {
            continue;
        }
        IO::FileWatcher::Instance()->Watch(sources[i], false, watchFlags, sourceChanged);
        this->sourceWatchPaths.Append(sources[i]);
    }
    this->compileQuietTimer.Start();
    n_printf("[NSharp] Compiling %s when its C# sources change\n", this->compileName.AsCharPtr());
}

//------------------------------------------------------------------------------
/**
    A save comes as several events, and saving many files at once as many more, so the build starts once
    nothing has changed for a moment. A build that succeeds writes the assembly, which the reload picks up.
*/
void
ScriptFeatureUnit::UpdateCompileOnSave()
{
    if (this->sourceWatchPaths.IsEmpty())
    {
        return;
    }

    this->changedSources.DequeueAll(this->changedSourceNames);
    if (!this->changedSourceNames.IsEmpty())
    {
        this->compilePending = true;
        this->compileQuietTimer.Reset();
        this->changedSourceNames.Clear();
    }

    if (this->compileProcess != System::InvalidProcessId)
    {
        if (System::IsProcessRunning(this->compileProcess))
        {
            return;
        }
        this->FinishCompile();
    }

    const Timing::Time quietTime = 0.3;
    if (!this->compilePending || this->compileQuietTimer.GetTime() < quietTime)
    {
        return;
    }

    this->compilePending = false;
    this->compileOutput = IO::MemoryStream::Create();

    System::ProcessStartInfo startInfo;
    startInfo.exePath = this->compileExe;
    startInfo.args = this->compileArgs;
    startInfo.consoleWindow = false;
    startInfo.outputStream = this->compileOutput;
    this->compileProcess = System::StartProcess(startInfo);
    if (this->compileProcess == System::InvalidProcessId)
    {
        n_warning("[NSharp] Could not start '%s' to compile %s\n", this->compileExe.AsCharPtr(), this->compileName.AsCharPtr());
        this->compileOutput = nullptr;
        return;
    }
    n_printf("[NSharp] Compiling %s\n", this->compileName.AsCharPtr());
}

//------------------------------------------------------------------------------
/**
    MSBuild writes errors and warnings to its standard output. Only the errors are passed on: the warnings
    are the same ones every build prints, and would bury the error that stopped this one.
*/
void
ScriptFeatureUnit::FinishCompile()
{
    uint exitCode = System::WaitForProcess(this->compileProcess);
    this->compileProcess = System::InvalidProcessId;

    Util::String errors;
    SizeT numErrors = 0;
    if (this->compileOutput.isvalid() && this->compileOutput->GetSize() > 0)
    {
        this->compileOutput->SetAccessMode(IO::Stream::ReadAccess);
        Ptr<IO::TextReader> reader = IO::TextReader::Create();
        reader->SetStream(this->compileOutput);
        if (reader->Open())
        {
            while (!reader->Eof())
            {
                Util::String line = reader->ReadLine();
                if (line.FindStringIndex(": error ") != InvalidIndex)
                {
                    // MSBuild ends a line with the project it came from, which is always this one
                    IndexT projectIndex = line.FindStringIndex(" [");
                    if (projectIndex != InvalidIndex && line.EndsWithString("]"))
                    {
                        line.TerminateAtIndex(projectIndex);
                    }
                    line.Trim(" \r\t");
                    errors.Append("\n    ");
                    errors.Append(line);
                    numErrors++;
                }
            }
            reader->Close();
        }
    }
    this->compileOutput = nullptr;

    if (exitCode == 0)
    {
        n_printf("[NSharp] Compiled %s\n", this->compileName.AsCharPtr());
    }
    else if (numErrors > 0)
    {
        n_warning("[NSharp] %s did not compile, %d error(s):%s\n", this->compileName.AsCharPtr(), numErrors, errors.AsCharPtr());
    }
    else
    {
        n_warning("[NSharp] Compiling %s failed with exit code %d\n", this->compileName.AsCharPtr(), exitCode);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
ScriptFeatureUnit::OnDeactivate()
{
#if WITH_NEBULA_EDITOR
    // The extension holds these as plain function pointers, so this side takes them back
    ClearEditorContributions();
#endif

    if (IO::FileWatcher::HasInstance() && !this->reloadWatchPath.IsEmpty())
    {
        IO::FileWatcher::Instance()->Unwatch(this->reloadWatchPath);
    }
    if (IO::FileWatcher::HasInstance())
    {
        for (IndexT i = 0; i < this->sourceWatchPaths.Size(); i++)
        {
            IO::FileWatcher::Instance()->Unwatch(this->sourceWatchPaths[i]);
        }
    }
    this->sourceWatchPaths.Clear();

    // A build still running is waited for, so it does not outlive the game. Its result is dropped
    if (this->compileProcess != System::InvalidProcessId)
    {
        System::WaitForProcess(this->compileProcess);
        this->compileProcess = System::InvalidProcessId;
    }

    for (IndexT i = 0; i < this->worldEntityCounts.Size(); i++)
    {
        Game::World* world = Game::GetWorld(this->worldEntityCounts.KeyAtIndex(i));
        if (world != nullptr)
            world->SetEntityCreatedCallback(Game::EntityCreatedCallback());
    }
    this->worldEntityCounts.Clear();
    this->entityCreateQueue.Clear();
    this->flushEntityCreates = nullptr;
    this->collectGarbage = nullptr;
    this->clearWorld = nullptr;

    // The panel holds nothing itself, but these pointers go stale when the server closes below
    MemoryProfile::Clear();

    if (this->engineAssemblyId == Scripting::AssemblyId::Invalid())
    {
        this->server->Close();
        FeatureUnit::OnDeactivate();
        return;
    }

    this->server->ExecUnmanagedCall(this->engineAssemblyId, this->exitEntry);
    this->server->Close();
    FeatureUnit::OnDeactivate();
}

//------------------------------------------------------------------------------
/**
*/
void
ScriptFeatureUnit::OnStart(Game::World* world)
{
    if (this->engineAssemblyId == Scripting::AssemblyId::Invalid())
        return;

    this->RegisterWorld(world);
}

//------------------------------------------------------------------------------
/**
*/
void
ScriptFeatureUnit::OnWorldCreated(Game::World* world)
{
    if (this->engineAssemblyId == Scripting::AssemblyId::Invalid())
        return;

    this->RegisterWorld(world);
}

//------------------------------------------------------------------------------
/**
*/
void
ScriptFeatureUnit::OnWorldDestroyed(Game::World* world)
{
    if (this->engineAssemblyId == Scripting::AssemblyId::Invalid() || world == nullptr)
    return;

    // A world id is a slot that the next world can take, so the mirror has to be dropped when the world
    // goes. Otherwise the entities of the destroyed world would still resolve against the recycled slot,
    // and a new world starting from index 0 generation 0 would produce the same ids.

    uint32_t worldId = world->GetWorldId();
    if (!this->worldEntityCounts.Contains(worldId))
        return; // nothing was mirrored for this world: it came after this feature attached, or the
                // feature already let go of its worlds at its own deactivate
    this->worldEntityCounts.Erase(worldId);

    if (this->clearWorld != nullptr)
        ((ClearWorldFn)this->clearWorld)(worldId);
}

//------------------------------------------------------------------------------
/**
    The editor's play-in-editor rebuild empties the world and copies the authored content over. The
    managed mirror loses its entities with that, and a property whose entity is gone is never
    deactivated, so a property that was running - one holding a resource or the window cursor, say -
    would be thrown away mid-run. Tell the mirror here, while the instances are still in the world
    and an OnDeactivate can still read them. A world that keeps simulating, which is what a play
    restart builds, keeps its properties running and answers for them itself.
*/
void
ScriptFeatureUnit::OnBeforeCleanup(Game::World* world)
{
    if (this->engineAssemblyId == Scripting::AssemblyId::Invalid() || world == nullptr)
        return;

    if (this->deactivateWorldProperties != nullptr)
        ((DeactivateWorldPropertiesFn)this->deactivateWorldProperties)(world->GetWorldId());

    FeatureUnit::OnBeforeCleanup(world);
}

//------------------------------------------------------------------------------
/**
*/
void
ScriptFeatureUnit::OnBeginFrame()
{
    if (this->engineAssemblyId == Scripting::AssemblyId::Invalid())
        return;

    this->UpdateCompileOnSave();

    this->reloadQueue.DequeueAll(this->reloads);

    if (!this->reloads.IsEmpty())
    {
        // Only reload the latest, clear the rest.
        this->server->ExecUnmanagedCall(
            this->engineAssemblyId,
            this->reloadEntry,
            this->reloads[this->reloads.Size() - 1]
        );
        this->reloads.Clear();
    }

    // Flush the entities created since the last frame and let the managed side consume them
    if (!this->entityCreateQueue.IsEmpty() && this->flushEntityCreates != nullptr)
    {
        // Deletion is deferred, so an entity that was created and destroyed in the same frame is no
        // longer valid by the time this runs. Filtering it out is what keeps the mirror from getting
        // a stale entry: the entity count would be the same as at the last sweep, so OnDecay would
        // not have swept it again.
        SizeT numValid = 0;
        for (IndexT i = 0; i < this->entityCreateQueue.Size(); i++)
        {
            Game::Entity entity = Game::Entity::FromId(this->entityCreateQueue[i]);
            Game::World* world = Game::GetWorld((Game::WorldId)entity.world);
            if (world != nullptr && world->IsValid(entity))
                this->entityCreateQueue[numValid++] = this->entityCreateQueue[i];
        }

        if (numValid > 0)
            ((FlushEntityCreateQueueFn)this->flushEntityCreates)(this->entityCreateQueue.Begin(), (int)numValid);

        this->entityCreateQueue.Clear();
    }

    this->server->ExecUnmanagedCall(this->engineAssemblyId, this->beginFrameEntry);
}

//------------------------------------------------------------------------------
/**
*/
void
ScriptFeatureUnit::OnFrame()
{
    if (this->engineAssemblyId == Scripting::AssemblyId::Invalid())
        return;

    this->server->ExecUnmanagedCall(this->engineAssemblyId, this->frameEntry);
}

//------------------------------------------------------------------------------
/**
*/
void
ScriptFeatureUnit::OnPhysicsFrame()
{
    if (this->engineAssemblyId == Scripting::AssemblyId::Invalid())
        return;

    this->server->ExecUnmanagedCall(this->engineAssemblyId, this->physicsFrameEntry);
}

//------------------------------------------------------------------------------
/**
*/
void
ScriptFeatureUnit::OnEndFrame()
{
    if (this->engineAssemblyId == Scripting::AssemblyId::Invalid())
        return;

    this->server->ExecUnmanagedCall(this->engineAssemblyId, this->endFrameEntry);
}

//------------------------------------------------------------------------------
/**
    Entity deletion is deferred, and the game server runs ManageEntities() before OnDecay(), so this
    is the point where the managed side can drop entities that no longer exist natively. Worlds
    whose entity count did not change are ignored
*/
void
ScriptFeatureUnit::OnDecay()
{
    if (this->engineAssemblyId == Scripting::AssemblyId::Invalid() || this->collectGarbage == nullptr)
        return;

    for (IndexT i = 0; i < this->worldEntityCounts.Size(); i++)
    {
        uint32_t worldId = (uint32_t)this->worldEntityCounts.KeyAtIndex(i);
        Game::World* world = Game::GetWorld(worldId);
        if (world == nullptr)
            continue;

        SizeT numEntities = world->GetNumEntities();
        if (numEntities == this->worldEntityCounts.ValueAtIndex(i))
            continue;

        this->worldEntityCounts.ValueAtIndex(i) = numEntities;
        ((CollectGarbageFn)this->collectGarbage)(worldId);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
ScriptFeatureUnit::OnRenderDebug()
{
    // TODO: implement me!
}

} // namespace Scripting
