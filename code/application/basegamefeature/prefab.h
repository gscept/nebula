#pragma once
//------------------------------------------------------------------------------
/**
    @file prefab.h

    Instantiating a prefab at runtime. A prefab file is a level file (the editor saves both the same way), so
    instantiating one is loading it with the LevelParser into a world, with new entities each time, and
    placing its roots.

    A prefab that holds instances of other prefabs is not resolved: only the entities the file itself writes
    out are created.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "game/entity.h"
#include "io/uri.h"
#include "math/vec3.h"
#include "math/quat.h"
#include "util/array.h"

namespace Game
{
class World;
}

namespace BaseGameFeature
{

/// Load a prefab file into the world. Its root entities (those without a parent) are moved by the given
/// transform: a root stored at the prefab's origin lands on position, turned by orientation. Returns every
/// entity created, the roots first; empty if the file can't be read.
Util::Array<Game::Entity> InstantiatePrefab(Game::World* world, const IO::URI& path, const Math::vec3& position,
    const Math::quat& orientation);

} // namespace BaseGameFeature
