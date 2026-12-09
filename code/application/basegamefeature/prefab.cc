//------------------------------------------------------------------------------
//  @file prefab.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "prefab.h"
#include "levelparser.h"
#include "game/world.h"
#include "io/ioserver.h"
#include "io/jsonreader.h"
#include "basegamefeature/components/basegamefeature.h"
#include "basegamefeature/components/position.h"
#include "basegamefeature/components/orientation.h"

namespace BaseGameFeature
{

//------------------------------------------------------------------------------
/**
*/
Util::Array<Game::Entity>
InstantiatePrefab(Game::World* world, const IO::URI& path, const Math::vec3& position, const Math::quat& orientation)
{
    if (world == nullptr)
        return {};

    Ptr<IO::JsonReader> reader = IO::JsonReader::Create();
    reader->SetStream(IO::CreateStream(path));
    if (!reader->Open())
    {
        n_warning("InstantiatePrefab: could not open '%s'\n", path.LocalPath().AsCharPtr());
        return {};
    }

    // the parser places the roots before their components are set up, so a model, light or particle effect
    // starts where the prefab goes rather than at its file's origin
    Ptr<LevelParser> parser = LevelParser::Create();
    parser->SetWorld(world);
    parser->SetRootTransform(position, orientation);
    Util::Array<Game::Entity> entities = parser->LoadJsonLevel(reader);
    reader->Close();

    // The roots are the entities nothing parents; their children follow them through their HTransform
    Util::Array<Game::Entity> roots, children;
    for (Game::Entity entity : entities)
    {
        bool isChild = false;
        if (world->HasComponent<Game::HTransform>(entity))
        {
            Game::HTransform h = world->GetComponent<Game::HTransform>(entity);
            isChild = world->IsValid(h.parent);
        }
        (isChild ? children : roots).Append(entity);
    }

    roots.AppendArray(children);
    return roots;
}

} // namespace BaseGameFeature
