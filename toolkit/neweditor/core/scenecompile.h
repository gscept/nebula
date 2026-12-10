#pragma once
//------------------------------------------------------------------------------
/**
    Turning authored '.scn' scene files into compiled '.nscn' scenes.

    The compile is the editor's scene model read once and written through the world's scene export,
    so it needs this process's component types and scene extensions registered. Both the editor's
    'scenes compile' command and a headless compile run through the functions here, which keeps
    their results identical.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "core/types.h"
#include "util/delegate.h"
#include "util/set.h"
#include "util/string.h"
#include "neweditor/base/editorlog.h"

namespace Editor
{
class Shell;

/// counts one compile pass made of: what was written, what was already current, what failed, and
/// what compiled files were removed because no scene file stands behind them anymore
struct SceneCompileResult
{
    IndexT written = 0;
    IndexT upToDate = 0;
    IndexT failed = 0;
    IndexT staleRemoved = 0;
};

/// how a compile reports what it did: the console panel gets its log message type, and a headless
/// compile gets a function that prints
using SceneCompileLog = Util::Delegate<void(LogMessageType, const Util::String&)>;

/// the compiled form of an authored scene path: the same place under 'export:scenes' as the file
/// has under 'work:scenes', with the '.nscn' extension. Answers empty when the path is not an
/// authored scene path, so a caller can tell there is nothing to compile
Util::String CompiledScenePath(const Util::String& scnPath);

/// compile one authored scene file into its compiled form. False when the file could not be read
/// or the compiled scene could not be written; what went wrong goes to the log
bool CompileSceneFile(const Util::String& scnPath, const Util::String& nscnPath, Shell* shell, const SceneCompileLog& log);

/// walk every '.scn' file under rootDir and write the ones that are newer than their compiled form
/// (all of them with force), mirroring the tree under 'export:scenes'. Afterwards, compiled scenes
/// in this scan's own mirrored subtree that no scene file accounts for are removed. The shell is
/// what the scene model logs to; pass 0 for a headless compile, its messages go to the console
SceneCompileResult CompileSceneFiles(const Util::String& rootDir, bool force, Shell* shell, const SceneCompileLog& log);

} // namespace Editor
