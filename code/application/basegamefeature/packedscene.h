#pragma once
//------------------------------------------------------------------------------
/**
    @file packedscene.h

    @copyright
    (C) 2024 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "core/refcounted.h"
#include "io/filetime.h"
#include "math/quat.h"
#include "math/vec3.h"
#include "memdb/database.h"
#include "game/entity.h"
#include "util/array.h"
#include "util/string.h"
#include "util/stringatom.h"

namespace Game
{

class World;

//------------------------------------------------------------------------------
/**
    @class Game::PackedScene

    @brief A compiled scene, loaded once, that can be instantiated into a world many times.

    @details A packed scene contains all information of a scene
    in memory-packed entity groups that correspont to a table in the
    game world. When instantiating, the entity groups are effectively
    just mem-copied into the game world, and then initialized.

    Entity references inside component fields are stored as rows inside the file, and each
    instantiation replaces them with the entities it allocated, so instantiating the same packed
    scene twice gives two sets of entities that reference each other within their own set.

    Scene extension data (feature data the components cannot hold, like script properties) is kept
    as the text the extension produced when the file was made. Instantiating hands that text back
    to the extension, together with the file's guid map, the way the editor does it when it reads
    a scene file.

    The scene's data is reference counted: keep it through a Ptr, and it is released when the last
    reference goes away, with nothing to unload by hand. Preloading the same file again while one
    is loaded and unchanged gives a reference to the same loaded scene, not a second copy. A world
    that goes away makes every scene it preloaded unusable: instantiating then answers empty, and
    nothing crashes.

    PackedScenes are loaded through a game world and should not be created using `new`.

    @see Game::World::PreloadScene
    @see Game::World::UnloadScene
*/
class PackedScene : public Core::RefCounted
{
    __DeclareClass(PackedScene);
public:
    /// the packed format version this build writes, and the only one it reads
    static constexpr uint32_t FormatVersion = 2;
    /// what a component's entity field holds in the file when it references nothing in the scene.
    /// No real row inside a scene reaches this value, since a scene holds far fewer entities
    static constexpr uint64_t InvalidEntityRef = 0xFFFFFFFFFFFFFFFF;

    /// instantiates the scene into the world it was preloaded against, as the file stands
    Util::Array<Game::Entity> Instantiate() const;

    /// instantiates the scene where it is placed: the root entities (those without a parent) land
    /// so that the file's origin comes to position, turned by orientation, and their children follow
    /// them. The roots come back first
    Util::Array<Game::Entity> Instantiate(const Math::vec3& position, const Math::quat& orientation) const;

private:
    /// puts the rows in the world, moves the roots to their place and then sets the components up,
    /// so a component that reads its entity's transform when it is set up reads where it was placed
    Util::Array<Game::Entity> Create(const Math::vec3& position, const Math::quat& orientation) const;

    friend class World;

    PackedScene() {}; // only worlds may create this

    // the last reference dropping destroys this: it frees the packed columns, and takes itself
    // out of the world's loaded-scene lookup while that world still lives
    ~PackedScene();

    // the destination world if we are to instantiate this scene. A world being destroyed clears
    // this on every scene it preloaded, so instantiating answers empty instead of failing
    Game::World* world = nullptr;

    // the name this scene is registered under in the world, empty once it is not registered
    Util::String loadedPath;

    // when the file was read, so a preloading that finds the file recompiled loads the new one
    IO::FileTime fileTime;

    // a place in a column where a component keeps an entity reference, which is replaced with a
    // real entity of the destination world when the scene is instantiated
    struct EntityFieldLocation
    {
        MemDb::ColumnIndex column;
        SizeT typeSize;
        SizeT byteOffset;
    };

    // one extension's text for one row of this group, as the file has it
    struct RowExtension
    {
        SizeT row;
        Util::StringAtom name;
        Util::Array<char> text; // includes the terminating zero
    };

    struct EntityGroup
    {
        MemDb::TableId dstTable;
        SizeT numRows;
        ubyte* columns = nullptr;
        Util::Array<EntityFieldLocation> entityFields;
        Util::Array<RowExtension> extensions;
    };

    // a guid the authored file named an entity by, and the flat row that entity sits on: the rows
    // of the groups before its own, plus its row in its own group
    struct GuidEntity
    {
        Util::String guid;
        uint32_t flatRow;
    };

    Util::Array<EntityGroup> tables;
    Util::Array<GuidEntity> extensionGuids;
};

} // namespace Game
