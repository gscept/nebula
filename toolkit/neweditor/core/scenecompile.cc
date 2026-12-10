//------------------------------------------------------------------------------
//  @file scenecompile.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "neweditor/core/scenecompile.h"
#include "neweditor/api/shell.h"
#include "neweditor/model/scene.h"
#include "basegamefeature/scenedocument.h"
#include "game/world.h"
#include "io/assignregistry.h"
#include "io/fswrapper.h"
#include "io/ioserver.h"
#include "io/uri.h"

namespace Editor
{

//------------------------------------------------------------------------------
/**
*/
Util::String
CompiledScenePath(const Util::String& scnPath)
{
    // The rule is about places, not names: compare local paths, so a scene file named through
    // 'scene:', through 'work:', or as a plain path all get the same answer. No 'work:' assign,
    // as in a packaged game, means there is no authored tree to mirror
    if (!IO::AssignRegistry::HasInstance() || !IO::AssignRegistry::Instance()->IsValid() ||
        !IO::AssignRegistry::Instance()->HasAssign("work"))
        return "";

    const Util::String workRoot =
        IO::AssignRegistry::Instance()->ResolveAssigns(IO::URI("work:scenes")).LocalPath();
    const Util::String local = IO::AssignRegistry::Instance()->ResolveAssigns(IO::URI(scnPath)).LocalPath();
    if (workRoot.IsEmpty() || local.IsEmpty() || !local.BeginsWithString(workRoot))
        return "";

    Util::String rel = local.ExtractRange(workRoot.Length(), local.Length() - workRoot.Length());
    if (!rel.BeginsWithString("/"))
        return ""; // a sibling whose name only starts like the scene folder, like 'work:scenes2'

    // the compiled scene mirrors the source tree: same place under 'export:scenes', other extension
    rel.StripFileExtension();
    return "export:scenes" + rel + ".nscn";
}

//------------------------------------------------------------------------------
/**
*/
bool
CompileSceneFile(const Util::String& scnPath, const Util::String& nscnPath, Shell* shell,
    const SceneCompileLog& log)
{
    // The file read once as a document, before it is loaded: text for an extension this process
    // does not have lives only in the document, and the export takes those texts as a fallback so
    // the compiled scene carries them anyway
    Ptr<SceneDocument> doc = SceneDocument::FromFile(scnPath);
    if (!doc.isvalid())
    {
        log(LogMessageType::N_ERROR, "Not compiling " + scnPath + ", the file cannot be read");
        return false;
    }

    Util::String name = scnPath;
    name.ExtractFileName();
    name.StripFileExtension();

    // A scene that never becomes a tab: it gets its own authoring world and reads the file exactly
    // the way a tab does, so prefab instances are expanded and entity references point at real
    // entities before the scene is written. It is not activated, because a compile has no use for
    // the sim world. Without a shell the scene model's own complaints go to the console instead
    Ptr<Scene> scene = Scene::Create();
    scene->Setup(shell, name);
    if (!scene->Load(scnPath))
    {
        log(LogMessageType::N_ERROR, "Not compiling " + scnPath + ", the file is unreadable or broken");
        scene->Discard();
        return false;
    }

    // What the compiled scene needs on top of the world's components: the guid every entity was
    // named by, so entity references inside extension texts can be resolved after instantiating,
    // and the extension texts the file carried
    Game::SceneExportInfo info;
    scene->BuildSceneMap(info.guidToEntity);

    for (IndexT e = 0; e < doc->entities.Size(); e++)
    {
        const DocumentEntity& record = doc->entities[e];

        IndexT const mapIndex = info.guidToEntity.FindIndex(record.guid);
        if (mapIndex == InvalidIndex)
            continue; // a record with no entity in the scene, like one removed from its prefab
        const Game::Entity entity = info.guidToEntity.ValueAtIndex(record.guid, mapIndex);

        for (IndexT x = 0; x < record.extensions.Size(); x++)
        {
            const DocumentExtension& extension = record.extensions[x];
            if (extension.json.IsEmpty())
                continue;

            Game::AuthoredExtensionData authored;
            authored.entity = entity;
            authored.name = extension.name;
            authored.text = extension.json;
            info.authoredExtensions.Append(std::move(authored));
        }
    }

    // the export tree may not have these folders yet
    IO::EnsureDirectoriesForFile(IO::URI(nscnPath));

    const bool written = scene->GetAuthoringWorld()->ExportScene(nscnPath, &info);
    scene->Discard();

    if (!written)
        log(LogMessageType::N_ERROR, "Could not write " + nscnPath);
    return written;
}

//------------------------------------------------------------------------------
//  the walk and the prune, one directory at a time. Both keep the same child path rule: an assign
//  root like 'work:' takes the name straight after the colon, every other directory takes a slash
//  between it and the name
//------------------------------------------------------------------------------

namespace
{
Util::String
ChildPath(const Util::String& parent, const Util::String& name)
{
    if (parent.EndsWithString(":"))
        return parent + name;
    return parent + "/" + name;
}

struct CompileWalkState
{
    Util::Set<Util::String>& expected;
    Shell* shell;
    const SceneCompileLog& log;
    SceneCompileResult& result;
};

void
CompileScenesInDir(const Util::String& dir, const Util::String& relDir, bool force, CompileWalkState& walk)
{
    Util::String base = dir;
    base.TrimRight("/");

    // subdirectories first, so the log walks the tree the way the files sit in it
    const Util::Array<Util::String> folders = IO::ListDirectories(base, "*");
    for (IndexT i = 0; i < folders.Size(); i++)
    {
        const Util::String subRel = relDir.IsEmpty() ? folders[i] : relDir + "/" + folders[i];
        CompileScenesInDir(ChildPath(base, folders[i]), subRel, force, walk);
    }

    const Util::Array<Util::String> files = IO::ListFiles(base, "*.scn");
    for (IndexT i = 0; i < files.Size(); i++)
    {
        const Util::String relFile = relDir.IsEmpty() ? files[i] : relDir + "/" + files[i];

        // the compiled scene mirrors the source tree: the same path under 'work:scenes', under
        // 'export:scenes', with the .nscn extension
        Util::String relNoExt = relFile;
        relNoExt.StripFileExtension();
        const Util::String scnPath = ChildPath(base, files[i]);
        const Util::String nscnPath = "export:scenes/" + relNoExt + ".nscn";

        // whatever scene the walk found has its compiled form accounted for, even if this compile
        // fails to write it: the file exists, so an older compiled form behind it is not stale
        walk.expected.Add(nscnPath);

        // a file whose compiled scene was written after the scene file was last saved is already
        // current, unless the compile was asked to redo everything
        if (!force)
        {
            IO::IOStat scnStat, nscnStat;
            if (IO::GetIOInfo(IO::URI(scnPath), scnStat, false) && IO::GetIOInfo(IO::URI(nscnPath), nscnStat, false) &&
                nscnStat.modifiedTime > scnStat.modifiedTime)
            {
                walk.result.upToDate++;
                continue;
            }
        }

        if (CompileSceneFile(scnPath, nscnPath, walk.shell, walk.log))
        {
            walk.result.written++;
            walk.log(LogMessageType::N_SYSTEM, "Compiled " + scnPath + " -> " + nscnPath);
        }
        else
            walk.result.failed++;
    }
}

void
PruneCompiledScenesInDir(const Util::String& dir, const Util::Set<Util::String>& expected,
    const SceneCompileLog& log, IndexT& removed)
{
    Util::String base = dir;
    base.TrimRight("/");

    const Util::Array<Util::String> folders = IO::ListDirectories(base, "*");
    for (IndexT i = 0; i < folders.Size(); i++)
    {
        PruneCompiledScenesInDir(ChildPath(base, folders[i]), expected, log, removed);
    }

    // the current extension, and the one compiled scenes had before the format was named after
    // scenes: files in the old format are swept here too, since nothing reads them anymore
    const char* patterns[] = { "*.nscn", "*.nlvl" };
    for (const char* pattern : patterns)
    {
        const Util::Array<Util::String> files = IO::ListFiles(base, pattern);
        for (IndexT i = 0; i < files.Size(); i++)
        {
            const Util::String path = ChildPath(base, files[i]);
            if (expected.Contains(path))
                continue;

            if (IO::DeleteFile(IO::URI(path)))
            {
                removed++;
                log(LogMessageType::N_SYSTEM, "Removed stale " + path);
            }
        }
    }
}

} // namespace

//------------------------------------------------------------------------------
/**
*/
SceneCompileResult
CompileSceneFiles(const Util::String& rootDir, bool force, Shell* shell, const SceneCompileLog& log)
{
    // a scan rooted deeper than the scene folder starts its names under the scene folder, so its
    // files land where spawning them will look for them
    const Util::String sceneRoot = "work:scenes";
    Util::String relRoot;
    if (rootDir.BeginsWithString(sceneRoot) && rootDir != sceneRoot)
    {
        relRoot = rootDir.ExtractRange(sceneRoot.Length(), rootDir.Length() - sceneRoot.Length());
        relRoot.TrimRight("/");
    }

    SceneCompileResult result;
    Util::Set<Util::String> expected;
    CompileWalkState walk{ expected, shell, log, result };
    CompileScenesInDir(rootDir, relRoot, force, walk);

    // compiled scenes the walk did not account for sit behind scene files that no longer exist.
    // The prune covers only this scan's own mirrored subtree, so a narrow scan can never delete
    // output of scenes it never looked at, and only scene-folder roots have a mirrored subtree the
    // compile rule knows the name of
    Util::String pruneDir;
    if (rootDir == sceneRoot)
        pruneDir = "export:scenes";
    else if (!relRoot.IsEmpty() && !rootDir.EndsWithString(".scn"))
        pruneDir = "export:scenes/" + relRoot;
    if (!pruneDir.IsEmpty() && IO::DirectoryExists(IO::URI(pruneDir + "/")))
        PruneCompiledScenesInDir(pruneDir, expected, log, result.staleRemoved);

    Util::String summary;
    summary.Format("Scene compile: %d written, %d up to date, %d failed, %d stale removed under %s",
        result.written, result.upToDate, result.failed, result.staleRemoved, rootDir.AsCharPtr());
    log(result.failed > 0 ? LogMessageType::N_ERROR : LogMessageType::N_SYSTEM, summary);
    return result;
}

} // namespace Editor
