#pragma once
//------------------------------------------------------------------------------
/**
    @class Editor::SceneCompileFeatureUnit

    A game app that compiles the project's authored scene files and exits, instead of running. The
    app attaches this feature in place of the editor UI when it gets '--compile-scenes': the
    project's game features are attached as usual, so the compile reads the scene files with the
    same component types and scene extensions a running game has.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "game/featureunit.h"

namespace Editor
{

class SceneCompileFeatureUnit : public Game::FeatureUnit
{
    __DeclareClass(SceneCompileFeatureUnit)
public:
    /// compile every authored scene once the app is up, then ask the app to exit
    virtual void OnBeginFrame() override;

    /// how many files the last compile could not write, -1 when no compile ran here
    static IndexT GetLastFailures();

private:
    bool done = false;
};

} // namespace Editor
