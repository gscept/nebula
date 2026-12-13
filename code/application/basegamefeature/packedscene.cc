//------------------------------------------------------------------------------
//  @file packedscene.cc
//  @copyright (C) 2024 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "basegamefeature/packedscene.h"
#include "io/ioserver.h"
#include "game/world.h"
#include "game/sceneextension.h"
#include "basegamefeature/components/position.h"
#include "basegamefeature/components/orientation.h"

namespace Game
{

__ImplementClass(Game::PackedScene, 'PSCN', Core::RefCounted);

//------------------------------------------------------------------------------
/**
*/
PackedScene::~PackedScene()
{
    for (auto& t : tables)
    {
        if (t.columns != nullptr)
            delete[] t.columns;
    }

    // while the world lives, the lookup must stop naming this after it is gone. A world that
    // already died cleared itself and this scene's link to it, so there is nothing to take
    if (this->world != nullptr)
        this->world->removeLoadedScene(this);
}

//------------------------------------------------------------------------------
/**
*/
Util::Array<Game::Entity>
PackedScene::Instantiate() const
{
    return this->Create(Math::vec3(0, 0, 0), Math::quat(0, 0, 0, 1));
}

//------------------------------------------------------------------------------
/**
*/
Util::Array<Game::Entity>
PackedScene::Create(const Math::vec3& position, const Math::quat& orientation) const
{
    // the world this was preloaded against can go away before this does, and outliving it makes
    // the scene unusable rather than dangerous
    if (this->world == nullptr)
    {
        n_warning("Preloaded scene '%s' was loaded against a world that is gone\n", this->loadedPath.AsCharPtr());
        return {};
    }

    SizeT totalEntities = 0;
    for (EntityGroup const& table : this->tables)
        totalEntities += table.numRows;
    Util::Array<Game::Entity> entities;
    entities.Reserve(totalEntities);

    // Put every row in place and give it an entity before anything is initialized or patched:
    // component fields still hold rows inside the file, and initializing a component with one of
    // those in one of its fields would let it treat a row number as an entity of this world
    for (IndexT i = 0; i < this->tables.Size(); i++)
    {
        EntityGroup const& dataTable = this->tables[i];
        MemDb::Table& table = this->world->GetDatabase()->GetTable(dataTable.dstTable);

        SizeT numRowsLeft = dataTable.numRows;

        MemDb::Table::Partition* partition = table.GetCurrentPartition();
        if (partition == nullptr || partition->numRows == MemDb::Table::Partition::CAPACITY)
            partition = table.NewPartition();


        // Create new partitions and fill them with data from table
        SizeT rowsProcessed = 0;
        while (numRowsLeft > 0)
        {
            SizeT numRows = Math::min(numRowsLeft, (SizeT)MemDb::Table::Partition::CAPACITY - (SizeT)partition->numRows);
            numRowsLeft -= numRows;

            SizeT const numColumns = table.GetAttributes().Size();
            SizeT byteOffset = 0;
            for (IndexT columnIndex = 0; columnIndex < numColumns; columnIndex++)
            {
                // TODO: maybe store this in the EntityGroup upon preloading.
                SizeT const typeSize = MemDb::AttributeRegistry::TypeSize(table.GetAttributes()[columnIndex]);
                SizeT const numBytes = numRows * typeSize;
                ubyte* src = dataTable.columns + byteOffset + (rowsProcessed * typeSize);
                Memory::Copy(src, (byte*)partition->columns[columnIndex] + (partition->numRows * typeSize), numBytes);
                byteOffset += dataTable.numRows * typeSize;
            }

            rowsProcessed += numRows;

            for (uint16_t rowIndex = partition->numRows; rowIndex < partition->numRows + numRows; rowIndex++)
            {
                partition->validRows.SetBit(rowIndex);
                Game::Entity entity = this->world->AllocateEntityId();

                Game::EntityMapping& mapping = this->world->entityMap[entity.index];
                mapping.table = dataTable.dstTable;
                mapping.instance = {.partition = partition->partitionId, .index = rowIndex};

                // Set the owner of this instance.
                MemDb::Table& table = this->world->GetDatabase()->GetTable(mapping.table);
                Game::Entity* owners =
                    (Game::Entity*)table.GetBuffer(mapping.instance.partition, Game::Entity::Traits::fixed_column_index);
                owners[mapping.instance.index] = entity;

                entities.Append(entity);

                // these entities skip AllocateInstance, so the world's created-callback would
                // never reach whoever mirrors this world's entities unless it is called here
                this->world->NotifyEntityCreated(entity);
            }

            partition->numRows += numRows;
            if (partition->numRows == MemDb::Table::Partition::CAPACITY)
                partition = table.NewPartition();
        }

        // update table numRows total
        table.SetNumRows(table.GetNumRows() + dataTable.numRows);
    }

    // Replace the file rows kept in component entity fields with the entities allocated just
    // above: two instantiations of the same scene give two sets of entities that reference each
    // other within their own set, and a row outside the file reads back as no entity
    SizeT groupRowOffset = 0;
    for (EntityGroup const& dataTable : this->tables)
    {
        if (!dataTable.entityFields.IsEmpty())
        {
            MemDb::Table& table = this->world->GetDatabase()->GetTable(dataTable.dstTable);
            for (EntityFieldLocation const& location : dataTable.entityFields)
            {
                for (SizeT row = 0; row < dataTable.numRows; row++)
                {
                    Game::Entity const entity = entities[groupRowOffset + row];
                    MemDb::RowId const instance = this->world->entityMap[entity.index].instance;
                    ubyte* column = (ubyte*)table.GetBuffer(instance.partition, location.column);
                    uint64_t* slot = (uint64_t*)(column + (instance.index * location.typeSize) + location.byteOffset);

                    if (*slot != InvalidEntityRef && *slot < (uint64_t)totalEntities)
                        *slot = uint64_t(entities[*slot]);
                    else
                        *slot = uint64_t(Game::Entity::Invalid());
                }
            }
        }
        groupRowOffset += dataTable.numRows;
    }

    // the roots are the entities nothing parents, and their children follow them through the
    // hierarchy. The roots are moved before their components are set up: a particle effect or a
    // physics actor reads its entity's transform when it is set up, and would start at the file's
    // origin and be moved there a frame later
    if (position != Math::vec3(0, 0, 0) || orientation != Math::quat(0, 0, 0, 1))
    {
        for (Game::Entity entity : entities)
        {
            if (this->world->HasComponent<Game::HTransform>(entity))
            {
                const Game::HTransform h = this->world->GetComponent<Game::HTransform>(entity);
                if (this->world->IsValid(h.parent))
                    continue; // a child comes to its place through its parent instead
            }

            if (this->world->HasComponent<Game::Position>(entity))
            {
                const Math::vec3 p = this->world->GetComponent<Game::Position>(entity);
                this->world->SetComponent<Game::Position>(entity,
                    Game::Position(position + Math::rotate(orientation, p)));
            }
            if (this->world->HasComponent<Game::Orientation>(entity))
            {
                const Math::quat q = this->world->GetComponent<Game::Orientation>(entity);
                this->world->SetComponent<Game::Orientation>(entity, Game::Orientation(orientation * q));
            }
        }
    }

    // Components are set up now that their entity fields point at real entities of this world
    if (this->world->componentInitializationEnabled)
    {
        for (Game::Entity const& entity : entities)
        {
            Game::EntityMapping const& mapping = this->world->entityMap[entity.index];
            this->world->InitializeInstance(entity, mapping.table, mapping.instance);
        }
    }

    // Extensions are applied last, the way the editor does it when it reads a scene file: their text can name
    // other entities in the scene by guid, so it can only be applied once every entity it could
    // name exists, and an extension this build doesn't have is skipped
    IndexT numExtensions = 0;
    for (EntityGroup const& group : this->tables)
        numExtensions += group.extensions.Size();
    if (numExtensions > 0)
    {
        if (!this->extensionGuids.IsEmpty())
        {
            Util::String pairs;
            for (GuidEntity const& guidEntity : this->extensionGuids)
            {
                if (!pairs.IsEmpty())
                    pairs += ";";
                pairs += guidEntity.guid;
                pairs += ":";
                pairs += Util::String::FromUInt64(uint64_t(entities[guidEntity.flatRow]));
            }

            for (Game::SceneExtension const& extension : Game::SceneExtensionRegistry::GetAllExtensions())
            {
                if (extension.refContext != nullptr)
                    extension.refContext(pairs.AsCharPtr());
            }
        }

        SizeT extensionRowOffset = 0;
        for (EntityGroup const& group : this->tables)
        {
            for (RowExtension const& rowExtension : group.extensions)
            {
                Game::SceneExtension const* extension = Game::SceneExtensionRegistry::GetExtension(rowExtension.name);
                if (extension != nullptr && extension->apply != nullptr)
                    extension->apply(entities[extensionRowOffset + rowExtension.row], rowExtension.text.Begin());
            }
            extensionRowOffset += group.numRows;
        }
    }

    return entities;
}

//------------------------------------------------------------------------------
/**
*/
Util::Array<Game::Entity>
PackedScene::Instantiate(const Math::vec3& position, const Math::quat& orientation) const
{
    Util::Array<Game::Entity> entities = this->Create(position, orientation);
    if (entities.IsEmpty())
        return entities;

    // whoever spawns a scene wants its root first, so the roots come before the children this
    // instantiation also created
    Util::Array<Game::Entity> roots, children;
    for (Game::Entity entity : entities)
    {
        bool isChild = false;
        if (this->world->HasComponent<Game::HTransform>(entity))
        {
            const Game::HTransform h = this->world->GetComponent<Game::HTransform>(entity);
            isChild = this->world->IsValid(h.parent);
        }
        (isChild ? children : roots).Append(entity);
    }

    roots.AppendArray(children);
    return roots;
}

} // namespace Game
