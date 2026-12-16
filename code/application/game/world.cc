//------------------------------------------------------------------------------
//  @file entitypool.cc
//  @copyright (C) 2021-2024 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "world.h"
#include "profiling/profiling.h"
#include "gameserver.h"
#include "api.h"
#include "category.h"
#include "util/queue.h"
#include "memdb/database.h"
#include "memdb/table.h"
#include "entitypool.h"
#include "memory/arenaallocator.h"
#include "ids/idallocator.h"
#include "imgui.h"
#include "basegamefeature/components/basegamefeature.h"
#include "basegamefeature/components/position.h"
#include "basegamefeature/components/orientation.h"
#include "basegamefeature/components/scale.h"
#include "io/binaryreader.h"
#include "io/assignregistry.h"
#include "io/ioserver.h"
#include "basegamefeature/packedscene.h"
#include "game/sceneextension.h"
#include "flat/game/scene.h"
#include "util/blob.h"
#include "basegamefeature/managers/transformhierarchy.h"

namespace Game
{

//------------------------------------------------------------------------------
/**
*/
World*
GetWorld(WorldHash hash)
{
    return GameServer::Instance()->GetWorld(hash);
}

//------------------------------------------------------------------------------
/**
*/
World*
GetWorld(WorldId id)
{
    return GameServer::Instance()->GetWorld(id);
}

//------------------------------------------------------------------------------
/**
*/
Ptr<TransformHierarchy>
World::GetHierarchy() const
{
    return this->hierarchy;
}

//------------------------------------------------------------------------------
/**
*/
World::World(WorldHash hash, WorldId id)
    : numEntities(0),
      hash(hash),
      worldId(id),
      pipeline(this)
{
    this->db = MemDb::Database::Create();

    this->hierarchy = TransformHierarchy::Create();
    this->hierarchy->Initialize(this);

    // Create a table that can hold new, empty entities
    MemDb::AttributeId attributes[4] = {
        Game::GetComponentId<Game::Entity>(),
        Game::GetComponentId<Game::Position>(),
        Game::GetComponentId<Game::Orientation>(),
        Game::GetComponentId<Game::Scale>()};
    MemDb::TableCreateInfo info = {.name = "Empty", .attributeIds = attributes, .numAttributes = 4};
    this->defaultTableId = this->db->CreateTable(info);

    // clang-format off
    this->pipeline.RegisterFrameEvent( 10,   "OnBeginFrame");
    this->pipeline.RegisterFrameEvent( 100,  "OnFrame");
    this->pipeline.RegisterFrameEvent( 200,  "OnEndFrame");
    // clang-format on
}

//------------------------------------------------------------------------------
/**
*/
World::~World()
{
    // scenes preloaded against this world become unusable rather than dangerous when it goes:
    // they answer empty to instantiating, and they stop reaching into this world as they die
    for (IndexT i = 0; i < this->loadedScenes.Size(); i++)
    {
        PackedScene* scene = this->loadedScenes.ValueAtIndex(i);
        scene->world = nullptr;
        scene->loadedPath.Clear();
    }
    this->loadedScenes.Clear();

    this->hierarchy = nullptr;
    this->db = nullptr;
}

//------------------------------------------------------------------------------
/**
*/
Ptr<PackedScene>
World::PreloadScene(Util::String const& path)
{
    // 'scene:name.scn' is the one name both the editor and the game use: the assign points it at
    // the authored folder in the editor and the compiled folder in the game, and the runtime form
    // always carries the .nscn extension. Anything else is opened as it stands
    Util::String resolved = path;
    if (resolved.BeginsWithString("scene:"))
    {
        resolved.StripFileExtension();
        resolved += ".nscn";

#if NEBULA_DEBUG
        // a dev build can see the authored file behind the scene name, so it can say when the
        // compiled one is older than it: the game would run an older version of the scene than the
        // one on disk. A packaged game has no 'work:' assign, and nothing to compare
        if (IO::AssignRegistry::HasInstance() && IO::AssignRegistry::Instance()->IsValid() &&
            IO::AssignRegistry::Instance()->HasAssign("work"))
        {
            Util::String authored = "work:scenes/" + path.ExtractRange(6, path.Length() - 6);
            IO::IOStat authoredStat, compiledStat;
            if (IO::GetIOInfo(IO::URI(authored), authoredStat, false) &&
                IO::GetIOInfo(IO::URI(resolved), compiledStat, false) &&
                authoredStat.modifiedTime > compiledStat.modifiedTime)
            {
                n_warning("PreloadScene: the scene file '%s' is newer than the compiled scene '%s', "
                    "the game runs the older version until it is compiled\n",
                    authored.AsCharPtr(), resolved.AsCharPtr());
            }
        }
#endif
    }

    // a scene that is already loaded and whose file has not changed since is shared rather than
    // read again. A file recompiled on disk drops out of the lookup, so the next preload reads the
    // new version, and what was read before stays usable for whoever still holds it
    IndexT loadedIndex = this->loadedScenes.FindIndex(resolved);
    if (loadedIndex != InvalidIndex)
    {
        PackedScene* loaded = this->loadedScenes.ValueAtIndex(loadedIndex);
        IO::IOStat stat;
        if (IO::GetIOInfo(IO::URI(resolved), stat, false) && loaded->fileTime == stat.modifiedTime)
            return Ptr<PackedScene>(loaded);
        this->removeLoadedScene(loaded);
    }

    Ptr<PackedScene> scene = PackedScene::Create();
    scene->world = this;

    Ptr<IO::BinaryReader> reader = IO::BinaryReader::Create();
    reader->SetStream(IO::CreateStream(resolved));
    reader->SetMemoryMappingEnabled(true);
    if (!reader->Open())
    {
        n_warning("PreloadScene: '%s' has no compiled scene at '%s', run 'scenes compile' in the editor\n",
            path.AsCharPtr(), resolved.AsCharPtr());
        return nullptr;
    }

    ubyte* data = reader->mapCursor;
    SizeT const dataSize = reader->GetStream()->GetSize();
    flatbuffers::Verifier verifier(data, dataSize);
    if (!Game::Serialization::VerifySceneBuffer(verifier))
    {
        n_warning("Packed scene '%s' is not a valid NSCN file\n", path.AsCharPtr());
        reader->Close();
        return nullptr;
    }

    auto flatScene = Game::Serialization::GetScene(data);

    // files made before the format had a version read back as 0 and are rejected, which keeps the
    // loader from reading an old layout as the one it knows
    if (flatScene->version() != PackedScene::FormatVersion)
    {
        n_warning("Packed scene '%s' has packed format version %u, this build reads version %u\n",
            path.AsCharPtr(), flatScene->version(), PackedScene::FormatVersion);
        reader->Close();
        return nullptr;
    }

    auto flatTables = flatScene->tables();
    auto flatDescriptions = flatScene->component_descriptions();
    auto flatStrings = flatScene->strings();
    if (flatTables == nullptr || flatDescriptions == nullptr || flatStrings == nullptr)
    {
        n_warning("Packed scene '%s' is missing required data\n", path.AsCharPtr());
        reader->Close();
        return nullptr;
    }

    Util::FixedArray<ComponentId> componentIds(flatDescriptions->size());
    uint componentIndex = 0;
    for (auto desc : *flatDescriptions)
    {
        if (desc == nullptr || desc->name() == nullptr || desc->fields() == nullptr)
        {
            n_warning("Packed scene '%s' contains an invalid component description\n", path.AsCharPtr());
            reader->Close();
            return nullptr;
        }
        const char* componentName = desc->name()->c_str();
        ComponentId cid = MemDb::AttributeRegistry::GetAttributeId(componentName);
        Game::ComponentInterface const* cInterface = cid != ComponentId::Invalid()
            ? static_cast<Game::ComponentInterface*>(MemDb::AttributeRegistry::GetAttribute(cid))
            : nullptr;
        if (cInterface == nullptr || cInterface->typeSize != desc->size() || cInterface->GetNumFields() != desc->fields()->size())
        {
            n_warning("Packed scene '%s' has an unknown or incompatible component '%s'\n", path.AsCharPtr(), componentName);
            reader->Close();
            return nullptr;
        }
        for (IndexT fieldIndex = 0; fieldIndex < cInterface->GetNumFields(); fieldIndex++)
        {
            auto flatField = (*desc->fields())[fieldIndex];
            if (flatField->name() == nullptr || flatField->type_name() == nullptr)
            {
                n_warning("Packed scene '%s' has an incomplete field description for component '%s'\n", path.AsCharPtr(), componentName);
                reader->Close();
                return nullptr;
            }
            if (Util::String::StrCmp(cInterface->GetFieldNames()[fieldIndex], flatField->name()->c_str()) != 0)
            {
                n_warning("Packed scene '%s' has an incompatible field layout for component '%s'\n", path.AsCharPtr(), componentName);
                reader->Close();
                return nullptr;
            }
            // the type and position of every field must match too, or the column's bytes would be
            // read as a layout the component no longer has
            if (Util::String::StrCmp(cInterface->GetFieldTypenames()[fieldIndex], flatField->type_name()->c_str()) != 0)
            {
                n_warning("Packed scene '%s' has field '%s' as type '%s' for component '%s', this build has type '%s'\n",
                    path.AsCharPtr(), flatField->name()->c_str(), flatField->type_name()->c_str(), componentName,
                    cInterface->GetFieldTypenames()[fieldIndex]);
                reader->Close();
                return nullptr;
            }
            if (flatField->byte_offset() != (uint32_t)cInterface->GetFieldByteOffsets()[fieldIndex])
            {
                n_warning("Packed scene '%s' has field '%s' at byte %u for component '%s', this build has it at byte %u\n",
                    path.AsCharPtr(), flatField->name()->c_str(), flatField->byte_offset(), componentName,
                    (uint32_t)cInterface->GetFieldByteOffsets()[fieldIndex]);
                reader->Close();
                return nullptr;
            }
        }
        componentIds[componentIndex++] = cid;
    }

    Util::FixedArray<Util::StringAtom> strings(flatStrings->size());

    for (uint32_t i = 0; i < flatStrings->size(); i++)
    {
        Util::StringAtom strAtm = (*flatStrings)[i]->data();
        strings[i] = strAtm;
    }

    for (auto table : *flatTables)
    {
        if (table == nullptr || table->components() == nullptr || table->columns() == nullptr)
        {
            n_warning("Packed scene '%s' contains an invalid entity group\n", path.AsCharPtr());
            reader->Close();
            return nullptr;
        }
        Game::PackedScene::EntityGroup entityGroup;

        size_t const numTableComponents = table->components()->size();
        if (numTableComponents == 0 || table->columns()->size() != numTableComponents || table->num_rows() == 0)
        {
            n_warning("Packed scene '%s' contains an invalid entity group\n", path.AsCharPtr());
            reader->Close();
            return nullptr;
        }
        Util::FixedArray<ComponentId> components((SizeT)numTableComponents);
        componentIndex = 0;
        for (auto c : *table->components())
        {
            if (c >= componentIds.Size())
            {
                n_warning("Packed scene '%s' contains an invalid component index\n", path.AsCharPtr());
                reader->Close();
                return nullptr;
            }
            ComponentId cid = componentIds[c];
            components[componentIndex++] = cid;
        }
        entityGroup.numRows = table->num_rows();

        size_t bytesInWholeTable = 0;
        for (IndexT columnIndex = 0; columnIndex < table->columns()->size(); columnIndex++)
        {
            auto column = (*table->columns())[columnIndex];
            if (column == nullptr || column->bytes() == nullptr)
            {
                n_warning("Packed scene '%s' contains an invalid column\n", path.AsCharPtr());
                reader->Close();
                return nullptr;
            }
            SizeT const expectedSize = entityGroup.numRows * MemDb::AttributeRegistry::TypeSize(components[columnIndex]);
            if (column->bytes()->size() != expectedSize)
            {
                n_warning("Packed scene '%s' contains an invalid column size\n", path.AsCharPtr());
                reader->Close();
                return nullptr;
            }
            bytesInWholeTable += column->bytes()->size();
        }

        entityGroup.columns = new byte[bytesInWholeTable];

        size_t offset = 0;
        for (auto column : *table->columns())
        {
            Memory::Copy(column->bytes()->data(), entityGroup.columns + offset, column->bytes()->size());
            offset += column->bytes()->size();
        }

        // Patch strings
        offset = 0;
        size_t const numComponents = components.Size();
        for (componentIndex = 0; componentIndex < numComponents; componentIndex++)
        {
            ComponentId const cid = components[componentIndex];
            auto component_description = (*flatScene->component_descriptions())[(*table->components())[componentIndex]];
            Game::ComponentInterface const* cInterface =
                static_cast<Game::ComponentInterface*>(MemDb::AttributeRegistry::GetAttribute(cid));

            size_t const bytesInColumn = entityGroup.numRows * cInterface->typeSize;

            size_t const numFields = cInterface->GetNumFields();
            for (IndexT i = 0; i < numFields; i++)
            {
                auto fieldTypename = cInterface->GetFieldTypenames()[i];
                auto component_field = (*component_description->fields())[i];

                // Check for strings and unpack them
                if (component_field->feature() == Game::Serialization::ComponentFieldFeature_StringAtom)
                {
                    ubyte* it = entityGroup.columns + offset;
                    it += cInterface->GetFieldByteOffsets()[i];
                    while (it < entityGroup.columns + offset + bytesInColumn)
                    {
                        static_assert(sizeof(Util::StringAtom) == sizeof(uint64_t));

                        Util::StringAtom* asStringAtom = reinterpret_cast<Util::StringAtom*>(it);
                        uint64_t asInt = *reinterpret_cast<uint64_t*>(it);
                        if (asInt >= strings.Size())
                        {
                            n_warning("Packed scene '%s' contains an invalid string index\n", path.AsCharPtr());
                            delete[] entityGroup.columns;
                            entityGroup.columns = nullptr;
                            reader->Close();
                            return nullptr;
                        }
                        *asStringAtom = strings[asInt];

                        it += cInterface->typeSize;
                    }
                }
                else if (component_field->feature() == Game::Serialization::ComponentFieldFeature_EntityId)
                {
                    // the field holds a row inside the file, not an entity of this world:
                    // instantiating replaces it, so it stays as it is in the packed columns
                    entityGroup.entityFields.Append(
                        {(MemDb::ColumnIndex)componentIndex, (SizeT)cInterface->typeSize, (SizeT)cInterface->GetFieldByteOffsets()[i]});
                }
            }
            offset += (*table->columns())[componentIndex]->bytes()->size();
        }
        // extension data comes along as opaque text: whatever the extension captured when the
        // file was made, kept whole whether or not this build has the extension
        if (table->extensions() != nullptr)
        {
            for (auto ext : *table->extensions())
            {
                if (ext == nullptr || ext->text() == nullptr || ext->name() >= strings.Size() || ext->row() >= entityGroup.numRows)
                {
                    n_warning("Packed scene '%s' contains an invalid entity extension\n", path.AsCharPtr());
                    delete[] entityGroup.columns;
                    entityGroup.columns = nullptr;
                    reader->Close();
                    return nullptr;
                }
                if (ext->text()->size() == 0)
                    continue; // no text for the extension, nothing to apply

                PackedScene::RowExtension rowExtension;
                rowExtension.row = ext->row();
                rowExtension.name = strings[ext->name()];
                auto bytes = ext->text();
                rowExtension.text.Reserve(bytes->size() + 1);
                for (auto byte : *bytes)
                    rowExtension.text.Append((char)byte);
                // apply is handed a C string; the file carries the terminating zero, but a file is
                // not trusted further than the verifier got
                if (rowExtension.text.Back() != '\0')
                    rowExtension.text.Append('\0');
                entityGroup.extensions.Append(std::move(rowExtension));
            }
        }

        entityGroup.dstTable = this->CreateEntityTable({.name = "", .components = components});
        scene->tables.Append(std::move(entityGroup));
    }

    SizeT totalRows = 0;
    for (auto const& group : scene->tables)
        totalRows += group.numRows;

    // the guids the authored file named its entities by, kept so that extension texts that name
    // entities by guid can be resolved to the entities an instantiation allocates
    if (flatScene->extension_refs() != nullptr)
    {
        for (auto ref : *flatScene->extension_refs())
        {
            if (ref == nullptr || ref->guid() == nullptr || ref->entity() >= totalRows)
            {
                n_warning("Packed scene '%s' contains an invalid extension reference\n", path.AsCharPtr());
                return nullptr;
            }
            PackedScene::GuidEntity guidEntity;
            guidEntity.guid = ref->guid()->c_str();
            guidEntity.flatRow = ref->entity();
            scene->extensionGuids.Append(std::move(guidEntity));
        }
    }

    reader->Close();

    // the file's timestamp says whether a later preload can share this one or has to read the
    // file again, and the name it was loaded under is how the lookup and this scene find each
    // other when either side lets go
    IO::IOStat stat;
    if (IO::GetIOInfo(IO::URI(resolved), stat, false))
        scene->fileTime = stat.modifiedTime;
    scene->loadedPath = resolved;
    this->loadedScenes.Add(resolved, scene);
    return scene;
}

//------------------------------------------------------------------------------
/**
*/
void
World::UnloadScene(Ptr<PackedScene> const& scene)
{
    if (scene.isvalid())
        this->removeLoadedScene(scene);
}

//------------------------------------------------------------------------------
/**
*/
void
World::removeLoadedScene(PackedScene* scene)
{
    IndexT index = this->loadedScenes.FindIndex(scene->loadedPath);
    if (index != InvalidIndex && this->loadedScenes.ValueAtIndex(index) == scene)
        this->loadedScenes.EraseAtIndex(index);
    scene->loadedPath.Clear();
}

//------------------------------------------------------------------------------
/**
*/
bool
World::ExportScene(Util::String const& path, SceneExportInfo const* info)
{
    using namespace Game::Serialization;
    using namespace flatbuffers;

    flatbuffers::FlatBufferBuilder builder;

    Util::HashTable<Game::ComponentId, IndexT> componentsUsed;

    std::vector<Offset<ComponentDescription>> descriptions;

    Ptr<MemDb::Database> db = this->GetDatabase();

    std::vector<Offset<EntityGroup>> entityGroups;

    std::vector<Offset<String>> strings;
    Util::HashTable<Util::StringAtom, uint> stringTable;

    // every entity in the file gets a row that the whole file agrees on, so a component field that
    // references an entity can write that entity's row instead of an id of this world, which means
    // nothing to whoever reads the file
    Util::HashTable<Game::Entity, uint32_t> entityToRow;
    uint32_t flatRow = 0;
    db->ForEachTable(
        [&](MemDb::TableId tid)
        {
            // necessary to defragment first, since we might have invalid instances in the partitions.
            this->Defragment(tid);

            MemDb::Table& table = db->GetTable(tid);
            if (table.GetNumRows() == 0)
                return;

            MemDb::Table::Partition* partition = table.GetFirstActivePartition();
            while (partition != nullptr)
            {
                Game::Entity* owners =
                    (Game::Entity*)table.GetBuffer(partition->partitionId, Game::Entity::Traits::fixed_column_index);
                for (SizeT rowIndex = 0; rowIndex < partition->numRows; rowIndex++)
                    entityToRow.Add(owners[rowIndex], flatRow++);

                partition = partition->next;
            }
        }
    );

    // the authored texts grouped by entity, so walking the tables finds them without searching
    Util::HashTable<Game::Entity, IndexT> authoredHead;
    Util::Array<IndexT> authoredNext;
    if (info != nullptr)
    {
        SizeT const numAuthored = info->authoredExtensions.Size();
        authoredNext.Resize(numAuthored);
        for (IndexT i = 0; i < (IndexT)numAuthored; i++)
        {
            Game::Entity entity = info->authoredExtensions[i].entity;
            IndexT head = InvalidIndex;
            if (authoredHead.Contains(entity))
                head = authoredHead[entity];
            authoredNext[i] = head;
            if (head == InvalidIndex)
                authoredHead.Add(entity, i);
            else
                authoredHead[entity] = i;
        }
    }

    // one entity's text for one extension written into the file, named through the string table
    auto appendExtension = [&](std::vector<Offset<EntityExtension>>& into, uint32_t row, Util::StringAtom name,
                               Util::String const& text)
    {
        uint nameIndex;
        IndexT const found = stringTable.FindIndex(name);
        if (found == InvalidIndex)
        {
            nameIndex = (uint)strings.size();
            strings.push_back(builder.CreateString(name.Value()));
            stringTable.Add(name, nameIndex);
        }
        else
        {
            nameIndex = stringTable.ValueAtIndex(name, found);
        }
        auto flat_text = builder.CreateVector((ubyte*)text.AsCharPtr(), text.Length() + 1);
        into.push_back(CreateEntityExtension(builder, row, nameIndex, flat_text));
    };

    db->ForEachTable(
        [&](MemDb::TableId tid)
        {
            // necessary to defragment first, since we might have invalid instances in the partitions.
            this->Defragment(tid);

            std::vector<uint> components;
            std::vector<Offset<Column>> columns;

            MemDb::Table& table = db->GetTable(tid);

            if (table.GetNumRows() == 0)
                return;

            auto const& attributes = table.GetAttributes();
            for (IndexT columnIndex = 0; columnIndex < attributes.Size(); columnIndex++)
            {
                Game::ComponentId cid = attributes[columnIndex];
                Game::ComponentInterface const* cInterface =
                    static_cast<Game::ComponentInterface*>(MemDb::AttributeRegistry::GetAttribute(cid));

                if (!componentsUsed.Contains(cid))
                {
                    std::vector<Offset<ComponentField>> fields;

                    for (IndexT i = 0; i < cInterface->GetNumFields(); i++)
                    {
                        auto field_name = builder.CreateString(cInterface->GetFieldNames()[i]);
                        auto field_typename = builder.CreateString(cInterface->GetFieldTypenames()[i]);

                        ComponentFieldFeature feature = ComponentFieldFeature::ComponentFieldFeature_Undefined;

                        const char* fieldTypename = cInterface->GetFieldTypenames()[i];
                        if (Util::String::StrCmp(fieldTypename, "Resources::ResourceName") == 0 ||
                            Util::String::StrCmp(fieldTypename, "string") == 0 ||
                            Util::String::StrCmp(fieldTypename, "Util::StringAtom") == 0)
                        {
                            feature = ComponentFieldFeature::ComponentFieldFeature_StringAtom;
                        }
                        else if (Util::String::StrCmp(fieldTypename, "Game::Entity") == 0 || Util::String::StrCmp(fieldTypename, "entity") == 0)
                        {
                            feature = ComponentFieldFeature::ComponentFieldFeature_EntityId;
                        }

                        // the type name and byte offset travel with the field so the loader can tell
                        // that a component changed since this file was made, instead of reading the
                        // column's bytes as the wrong layout
                        auto component_field = CreateComponentField(
                            builder, field_name, feature, field_typename, (uint32_t)cInterface->GetFieldByteOffsets()[i]);

                        fields.push_back(component_field);
                    }

                    auto vector_fields = builder.CreateVector(fields);
                    auto component_name = builder.CreateString(cInterface->GetFullyQualifiedName());
                    auto component_description =
                        CreateComponentDescription(builder, component_name, cInterface->typeSize, vector_fields);

                    descriptions.push_back(component_description);
                    componentsUsed.Add(cid, (IndexT)(descriptions.size() - 1));
                    components.push_back((uint32_t)(descriptions.size() - 1));
                }
                else
                {
                    components.push_back(componentsUsed[cid]);
                }

                // pack data from all partitions into single buffer
                SizeT const columnDataSize = table.GetNumRows() * cInterface->typeSize;
                ubyte* columnData = new ubyte[columnDataSize];

                MemDb::Table::Partition* currentPartition = table.GetFirstActivePartition();

                IndexT columnDataOffset = 0;
                while (currentPartition != nullptr)
                {
                    SizeT numBytesToCopy = currentPartition->numRows * cInterface->typeSize;
                    Memory::Copy((ubyte*)currentPartition->columns[columnIndex], columnData + columnDataOffset, numBytesToCopy);
                    columnDataOffset += numBytesToCopy;

                    currentPartition = currentPartition->next;
                }

                for (IndexT i = 0; i < cInterface->GetNumFields(); i++)
                {
                    auto fieldTypename = cInterface->GetFieldTypenames()[i];
                    // Check for strings and serialize them
                    // TODO: This could be improved and generalized so that we can
                    //       do the same for entity references and other reference types
                    if (Util::String::StrCmp(fieldTypename, "Resources::ResourceName") == 0 ||
                        Util::String::StrCmp(fieldTypename, "string") == 0 ||
                        Util::String::StrCmp(fieldTypename, "Util::StringAtom") == 0)
                    {
                        // This is a stringatom field, so we to serialize the
                        // string into the string table, and replace the
                        // pointer with an index into this table
                        ubyte* it = columnData;
                        it += cInterface->GetFieldByteOffsets()[i];
                        while (it < columnData + columnDataSize)
                        {
                            static_assert(sizeof(Util::StringAtom) == sizeof(uint64_t));

                            Util::StringAtom* asStringAtom = reinterpret_cast<Util::StringAtom*>(it);
                            uint64_t* asInt = reinterpret_cast<uint64_t*>(it);

                            IndexT const stringTableIndex = stringTable.FindIndex(*asStringAtom);
                            uint64_t stringIndex;
                            if (stringTableIndex == InvalidIndex)
                            {
                                auto flat_string = builder.CreateString(asStringAtom->Value());
                                stringIndex = strings.size();
                                strings.push_back(flat_string);

                                stringTable.Add(*asStringAtom, stringIndex);
                            }
                            else
                            {
                                stringIndex = stringTable.ValueAtIndex(*asStringAtom, stringTableIndex);
                            }
                            *asInt = stringIndex;

                            it += cInterface->typeSize;
                        }
                    }
                    else if (Util::String::StrCmp(fieldTypename, "Game::Entity") == 0 ||
                             Util::String::StrCmp(fieldTypename, "entity") == 0)
                    {
                        // write the row this file gives the referenced entity, so the reference means
                        // the same entity whoever reads the file, instead of one of this world only
                        ubyte* it = columnData;
                        it += cInterface->GetFieldByteOffsets()[i];
                        while (it < columnData + columnDataSize)
                        {
                            Game::Entity ref = *reinterpret_cast<Game::Entity*>(it);
                            uint64_t row = PackedScene::InvalidEntityRef;

                            IndexT const rowIndex = entityToRow.FindIndex(ref);
                            if (rowIndex != InvalidIndex)
                                row = entityToRow.ValueAtIndex(ref, rowIndex);

                            *reinterpret_cast<uint64_t*>(it) = row;

                            it += cInterface->typeSize;
                        }
                    }
                }

                auto vector_bytes = builder.CreateVector((ubyte*)columnData, columnDataSize);
                auto flat_column = CreateColumn(builder, vector_bytes);

                columns.push_back(flat_column);

                delete[] columnData;
            }

            // scene extension data comes along as opaque text: what the extension on this build
            // captures from the live world, and what the authored file carried for extensions
            // this build doesn't have
            std::vector<Offset<EntityExtension>> extensions;

            uint32_t groupRow = 0;
            MemDb::Table::Partition* rowPartition = table.GetFirstActivePartition();
            while (rowPartition != nullptr)
            {
                Game::Entity* owners =
                    (Game::Entity*)rowPartition->columns[Game::Entity::Traits::fixed_column_index];
                for (SizeT rowIndex = 0; rowIndex < rowPartition->numRows; rowIndex++, groupRow++)
                {
                    Game::Entity const entity = owners[rowIndex];

                    // names written from the live capture, so the file's text doesn't repeat one
                    Util::Array<Util::StringAtom> writtenNames;

                    for (Game::SceneExtension const& extension : Game::SceneExtensionRegistry::GetAllExtensions())
                    {
                        if (extension.capture == nullptr)
                            continue;

                        Util::String text;
                        extension.capture(entity, text);
                        if (text.IsEmpty())
                            continue;

                        writtenNames.Append(extension.name);
                        appendExtension(extensions, groupRow, extension.name, text);
                    }

                    if (info != nullptr)
                    {
                        for (IndexT entry = authoredHead.Contains(entity) ? authoredHead[entity] : InvalidIndex;
                             entry != InvalidIndex; entry = authoredNext[entry])
                        {
                            AuthoredExtensionData const& authored = info->authoredExtensions[entry];
                            if (writtenNames.FindIndex(authored.name) != InvalidIndex)
                                continue;

                            appendExtension(extensions, groupRow, authored.name, authored.text);
                        }
                    }
                }

                rowPartition = rowPartition->next;
            }

            auto vector_components = builder.CreateVector(components);
            auto vector_columns = builder.CreateVector(columns);
            auto vector_extensions = builder.CreateVector(extensions);

            auto flat_table = CreateEntityGroup(builder, vector_components, table.GetNumRows(), vector_columns, vector_extensions);

            entityGroups.push_back(flat_table);
        }
    );

    // the guids the authored file named its entities by, with the row each entity sits on: what
    // lets extension texts that name entities by guid resolve them again at runtime
    std::vector<Offset<GuidRef>> guidRefs;
    if (info != nullptr)
    {
        // HashTable's Begin/End are not const-qualified, although this walk reads only
        auto& guidToEntity = const_cast<Util::HashTable<Util::Guid, Game::Entity>&>(info->guidToEntity);
        for (auto it = guidToEntity.Begin(); it != guidToEntity.End(); it++)
        {
            IndexT const rowIndex = entityToRow.FindIndex(*it.val);
            if (rowIndex == InvalidIndex)
                continue; // the file named an entity that has no instance in this world

            auto flat_guid = builder.CreateString(it.key->AsString());
            guidRefs.push_back(CreateGuidRef(builder, flat_guid, entityToRow.ValueAtIndex(*it.val, rowIndex)));
        }
    }

    auto vector_entity_groups = builder.CreateVector(entityGroups);
    auto vector_descs = builder.CreateVector(descriptions);
    auto vector_strings = builder.CreateVector(strings);
    auto vector_guid_refs = builder.CreateVector(guidRefs);

    auto flat_scene = CreateScene(builder, PackedScene::FormatVersion, vector_descs, vector_entity_groups, vector_strings, vector_guid_refs);

    FinishSceneBuffer(builder, flat_scene);

    if (!IO::EnsureDirectoriesForFile(path))
    {
        n_warning("Could not create output directory for packed scene '%s'\n", path.AsCharPtr());
        return false;
    }

    Ptr<IO::BinaryWriter> writer = IO::BinaryWriter::Create();
    writer->SetStream(IO::CreateStream(path));
    if (!writer->Open())
    {
        n_warning("Could not open packed scene '%s' for writing\n", path.AsCharPtr());
        return false;
    }
    writer->WriteRawData(builder.GetBufferPointer(), builder.GetSize());
    writer->Close();
    return true;
}

//------------------------------------------------------------------------------
/**
*/
Entity
World::AllocateEntityId()
{
    Entity entity;
    if (this->pool.Allocate(entity))
    {
        this->entityMap.Append({MemDb::InvalidTableId, MemDb::InvalidRow});
        this->stagedHeads.Append(InvalidIndex);
    }
    entity.world = (uint32_t)this->worldId;
    this->numEntities++;
    return entity;
}

//------------------------------------------------------------------------------
/**
*/
void
World::DeallocateEntityId(Entity entity)
{
    n_assert(!this->HasInstance(entity));
    this->pool.Deallocate(entity);
    this->numEntities--;

    // The id goes back to the pool and can be given to another entity, so nothing may still be chained to it
    if (entity.index < (IndexT)this->stagedHeads.Size())
        this->stagedHeads[entity.index] = InvalidIndex;
}

//------------------------------------------------------------------------------
/**
*/
void
World::Start()
{
    // "Prefilter" the processors with the new table (insert the table in the cache that accepts it)
    this->pipeline.CacheTable(this->defaultTableId, this->db->GetTable(this->defaultTableId).GetSignature());
    this->pipeline.Begin();
}

//------------------------------------------------------------------------------
/**
*/
void
World::BeginFrame()
{
    this->pipeline.RunThru("OnBeginFrame");
    N_MARKER_BEGIN(WorldComponentCommands, Game);
    ExecuteAddComponentCommands();
    N_MARKER_END();
}

//------------------------------------------------------------------------------
/**
*/
void
World::SimFrame()
{
    this->pipeline.RunThru("OnFrame");
    N_MARKER_BEGIN(WorldComponentCommands, Game);
    ExecuteAddComponentCommands();
    N_MARKER_END();
}

//------------------------------------------------------------------------------
/**
*/
void
World::EndFrame()
{
    this->pipeline.RunThru("OnEndFrame");

    // remove first, then add
    N_MARKER_BEGIN(WorldComponentCommands, Game);
    ExecuteRemoveComponentCommands();
    ExecuteAddComponentCommands();
    N_MARKER_END();

    this->pipeline.RunRemaining();
    this->pipeline.Reset();
}

//------------------------------------------------------------------------------
/**
*/
void
World::OnLoad()
{
    // TODO: Implement me
}

//------------------------------------------------------------------------------
/**
*/
void
World::OnSave()
{
    // TODO: Implement me
}

//------------------------------------------------------------------------------
/**
*/
void
World::PrefilterProcessors()
{
    this->pipeline.Prefilter(!this->cacheValid);
    this->cacheValid = true;
}

//------------------------------------------------------------------------------
/**
*/
void
World::ManageEntities()
{
    // NOTE: The order of the following loops are important!

    // Clean up entities
    while (!this->deallocQueue.IsEmpty())
    {
        auto const cmd = this->deallocQueue.Dequeue();
        if (this->IsValid(cmd.entity))
        {
            MemDb::TableId const table = this->entityMap[cmd.entity.index].table;
            MemDb::RowId const row = this->entityMap[cmd.entity.index].instance;
            this->DeallocateInstance(table, row, cmd.entity);
            this->entityMap[cmd.entity.index].table = MemDb::InvalidTableId;
            this->entityMap[cmd.entity.index].instance = MemDb::InvalidRow;
            this->DeallocateEntityId(cmd.entity);
        }
    }

    // Allocate instances for new entities, reuse invalid instances if possible
    while (!this->allocQueue.IsEmpty())
    {
        auto const cmd = this->allocQueue.Dequeue();
        n_assert(this->IsValid(cmd.entity));
        //this->AllocateInstance(cmd.entity, cmd.tid);
        this->FinalizeAllocate(cmd.entity);
    }

    // Delete all remaining invalid instances
    Ptr<MemDb::Database> const& db = this->db;
    if (db.isvalid())
    {
        db->ForEachTable(
            [this](MemDb::TableId tid)
            {
                this->Defragment(tid);
            }
        );
    }
}

//------------------------------------------------------------------------------
/**
*/
void
World::Reset()
{
    this->cacheValid = false;

    this->allocQueue.Clear();
    this->deallocQueue.Clear();
    this->addStagedQueue.Clear();
    this->removeComponentQueue.Clear();

    this->componentStageAllocator.Release();
    this->stagedHeads.Fill(0, this->stagedHeads.Size(), InvalidIndex);

    this->db->Reset();
    this->hierarchy->Clear();
}

//------------------------------------------------------------------------------
/**
*/
Ptr<MemDb::Database>
World::GetDatabase()
{
    return this->db;
}

//------------------------------------------------------------------------------
/**
*/
void
World::NotifyEntityCreated(Entity entity)
{
    if (this->entityCreatedCallback.IsValid())
        this->entityCreatedCallback(this, entity);
}

//------------------------------------------------------------------------------
/**
*/
Game::Entity
World::CreateEntity(bool immediate)
{
    Entity const entity = this->AllocateEntityId();

    World::AllocateInstanceCommand cmd;
    cmd.entity = entity;

    if (immediate)
    {
        this->AllocateInstance(cmd.entity, this->defaultTableId);
    }
    else
    {
        this->allocQueue.Enqueue(std::move(cmd));
    }

    return entity;
}

//------------------------------------------------------------------------------
/**
*/
void
World::DeleteEntity(Game::Entity entity)
{
    n_assert(this->IsValid(entity));

    if (this->HasInstance(entity))
    {
        World::DeallocInstanceCommand cmd;
        cmd.entity = entity;

        this->deallocQueue.Enqueue(std::move(cmd));
    }
    else
    {
        // entity hasn't been instantiated, can just delete the id straight away.
        this->DeallocateEntityId(entity);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
World::DecayComponent(Game::ComponentId component, MemDb::TableId tableId, MemDb::ColumnIndex column, MemDb::RowId instance, Entity entity)
{
    if (MemDb::AttributeRegistry::Flags(component) & ComponentFlags::COMPONENTFLAG_DECAY)
        this->AppendToDecayBuffer(component, this->db->GetTable(tableId).GetValuePointer(column, instance));

    // run the decay callback if one is registered, independent of the decay buffer flag. The
    // component is still readable from its table while the callback runs
    ComponentInterface* cInterface = static_cast<ComponentInterface*>(MemDb::AttributeRegistry::GetAttribute(component));
    if (cInterface->Decay != nullptr)
    {
        cInterface->Decay(this, entity, this->db->GetTable(tableId).GetValuePointer(column, instance));
    }
}

//------------------------------------------------------------------------------
/**
*/
void
World::DecayComponentValue(Entity entity, ComponentId component)
{
    if (!(MemDb::AttributeRegistry::Flags(component) & ComponentFlags::COMPONENTFLAG_DECAY))
        return;
    if (!this->IsValid(entity) || !this->HasInstance(entity))
        return;

    const EntityMapping mapping = this->GetEntityMapping(entity);
    MemDb::Table& table = this->db->GetTable(mapping.table);
    if (!table.HasAttribute(component))
        return;
    this->AppendToDecayBuffer(component, table.GetValuePointer(table.GetAttributeIndex(component), mapping.instance));
}

//------------------------------------------------------------------------------
/**
*/
void
World::AppendToDecayBuffer(Game::ComponentId component, const void* value)
{
    if (component.id >= this->componentDecayTable.Size())
        this->componentDecayTable.Resize(
            component.id + 16
        ); // increment with a couple of extra elements, instead of doubling size, just to avoid extreme overallocation
    ComponentDecayBuffer& decayBuffer = this->componentDecayTable[component.id];

    uint64_t const typeSize = (uint64_t)MemDb::AttributeRegistry::TypeSize(component);

    if (decayBuffer.capacity == 0)
    {
        decayBuffer.size = 0;
        decayBuffer.capacity = 64;
        decayBuffer.buffer = Memory::Alloc(Memory::HeapType::DefaultHeap, decayBuffer.capacity * typeSize);
    }

    if (decayBuffer.capacity == decayBuffer.size)
    {
        void* oldBuffer = decayBuffer.buffer;
        decayBuffer.capacity *= 2;
        decayBuffer.buffer = Memory::Alloc(Memory::HeapType::DefaultHeap, decayBuffer.capacity * typeSize);
        Memory::Copy(oldBuffer, decayBuffer.buffer, typeSize * (uint64_t)decayBuffer.size);
        Memory::Free(Memory::HeapType::DefaultHeap, oldBuffer);
    }

    void* dst = ((byte*)decayBuffer.buffer) + (typeSize * (uint64_t)decayBuffer.size);
    decayBuffer.size++;
    Memory::Copy(value, dst, typeSize);

}

//------------------------------------------------------------------------------
/**
*/
void*
World::AddComponent(Entity entity, Game::ComponentId id)
{
    return this->AddComponent(entity, id, nullptr);
}

//------------------------------------------------------------------------------
/**
*/
void*
World::AddComponent(Entity entity, Game::ComponentId id, const void* value)
{
#if NEBULA_DEBUG
    n_assert2(
        !this->pipeline.IsRunningAsync(), "Adding component to entities while in an async processor is currently not supported!"
    );
#endif
    SizeT const typeSize = MemDb::AttributeRegistry::TypeSize(id);
    void* data = this->StageComponent(entity, id, value, typeSize);

    if (this->componentInitializationEnabled)
    {
        MemDb::Attribute* attr = MemDb::AttributeRegistry::GetAttribute(id);
        ComponentInterface* cInterface;
        cInterface = static_cast<ComponentInterface*>(attr);

        if (cInterface->Init != nullptr)
        {
            // run initialization function if it exists.
            cInterface->Init(this, entity, data);
        }
    }

    return data;
}

//------------------------------------------------------------------------------
/**
    Stage a component for an entity and put it on the entity's chain of staged commands. A staged component is
    not in the entity's table, so the chain is what answers for it until the queue runs. It is what lets an Init
    read a component that was staged before it
*/
void*
World::StageComponent(Game::Entity entity, Game::ComponentId component, const void* value, SizeT typeSize)
{
    void* data = this->componentStageAllocator.Alloc(typeSize);
    const void* initialValue = value != nullptr ? value : MemDb::AttributeRegistry::DefaultValue(component);
    Memory::Copy(initialValue, data, typeSize);

    IndexT const index = this->addStagedQueue.Size();

    AddStagedComponentCommand cmd;
    cmd.entity = entity;
    cmd.componentId = component;
    cmd.dataSize = typeSize;
    cmd.data = data;
    cmd.next = this->StagedHead(entity);
    this->addStagedQueue.Append(cmd);

    if (entity.index >= (IndexT)this->stagedHeads.Size())
        this->stagedHeads.Resize(entity.index + 256, InvalidIndex); // grow a bit extra
    this->stagedHeads[entity.index] = index;

    return data;
}

//------------------------------------------------------------------------------
/**
*/
IndexT
World::StagedHead(Game::Entity entity) const
{
    if (entity.index >= (IndexT)this->stagedHeads.Size())
        return InvalidIndex;

    return this->stagedHeads[entity.index];
}

//------------------------------------------------------------------------------
/**
    The component on the entity's chain of staged commands, or nullptr when the entity has no staged component
    with that id
*/
void*
World::FindStagedComponent(Game::Entity entity, Game::ComponentId component) const
{
    IndexT node = this->StagedHead(entity);
    while (node != InvalidIndex)
    {
        AddStagedComponentCommand const& cmd = this->addStagedQueue[node];
        if (cmd.componentId == component)
            return cmd.data;

        node = cmd.next;
    }

    return nullptr;
}

//------------------------------------------------------------------------------
/**
    The data of a component, read from the entity's table when it is there, otherwise from its chain of staged
    commands. Returns nullptr when the entity has neither

    Assumes the entity is valid.
*/
byte*
World::FindComponentData(Game::Entity entity, Game::ComponentId component) const
{
    if (this->HasInstance(entity))
    {
        EntityMapping mapping = this->GetEntityMapping(entity);
        MemDb::Table& tbl = this->db->GetTable(mapping.table);
        MemDb::ColumnIndex const attrIndex = tbl.GetAttributeIndex(component);
        if (attrIndex != MemDb::ColumnIndex::Invalid())
            return (byte*)tbl.GetValuePointer(attrIndex, mapping.instance);
    }

    return (byte*)this->FindStagedComponent(entity, component);
}

//------------------------------------------------------------------------------
/**
*/
void
World::RemoveComponent(Entity entity, ComponentId component)
{
#if NEBULA_DEBUG
    n_assert2(
        !this->pipeline.IsRunningAsync(),
        "Removing components from entities while executing an async processor is currently not supported!"
    );
#endif
    RemoveComponentCommand cmd = {
        .entity = entity,
        .componentId = component,
    };
    this->removeComponentQueue.Append(cmd);
}

//------------------------------------------------------------------------------
/**
*/
ComponentDecayBuffer const
World::GetDecayBuffer(Game::ComponentId component)
{
    if (component < this->componentDecayTable.Size())
        return this->componentDecayTable[component.id];
    else
        return ComponentDecayBuffer();
}

//------------------------------------------------------------------------------
/**
*/
void
World::ClearDecayBuffers()
{
    for (auto& cdb : this->componentDecayTable)
    {
        // TODO: shrink buffers if they're unreasonably big.
        cdb.size = 0;
    }
}

//------------------------------------------------------------------------------
/**
*/
bool
World::IsValid(Entity e) const
{
    return (uint32_t)this->worldId == e.world && this->pool.IsValid(e);
}

//------------------------------------------------------------------------------
/**
*/
bool
World::HasInstance(Entity e) const
{
    n_assert(this->IsValid(e));
    return this->entityMap[e.index].instance != MemDb::InvalidRow;
}

//------------------------------------------------------------------------------
/**
*/
EntityMapping
World::GetEntityMapping(Game::Entity entity) const
{
    n_assert(this->IsValid(entity));
    n_assert(this->HasInstance(entity));
    return this->entityMap[entity.index];
}

//------------------------------------------------------------------------------
/**
*/
SizeT
World::GetNumEntities() const
{
    return this->numEntities;
}

//------------------------------------------------------------------------------
/**
*/
void
World::SetEntityCreatedCallback(EntityCreatedCallback const& callback)
{
    this->entityCreatedCallback = callback;
}

//------------------------------------------------------------------------------
/**
*/
void
World::EnumerateEntities(EntityCreatedCallback const& callback)
{
    // The entity map covers every index the pool has ever allocated, so freed indices and indices
    // without an instance have to be skipped. The generation is read from the pool, which is what
    // makes an index belong to a live entity.
    for (IndexT i = 0; i < this->entityMap.Size(); i++)
    {
        EntityMapping mapping = this->entityMap[i];
        if (mapping.table == MemDb::InvalidTableId || mapping.instance == MemDb::InvalidRow)
            continue;

        Entity entity;
        entity.index = i;
        entity.generation = this->pool.generations[i];
        entity.world = this->worldId;

        if (this->pool.IsValid(entity))
            callback(this, entity);
    }
}

//------------------------------------------------------------------------------
/**
   TODO: This is not thread safe!
*/
bool
World::HasComponent(Game::Entity const entity, ComponentId const component) const
{
    if (this->IsValid(entity) && this->HasInstance(entity))
    {
        EntityMapping mapping = this->GetEntityMapping(entity);
        if (this->db->GetTable(mapping.table).HasAttribute(component))
            return true;
    }

    // The component can be staged rather than in the entity's table. The chain is the only place it is before
    // the queue runs, which is where an Init reads the entity
    return this->FindStagedComponent(entity, component) != nullptr;
}

//------------------------------------------------------------------------------
/**
*/
SizeT
World::GetNumInstances(MemDb::TableId tid)
{
    return this->db->GetTable(tid).GetNumRows();
}

//------------------------------------------------------------------------------
/**
*/
void
World::ExecuteAddComponentCommands()
{
    auto sortFunc = [](const void* lhs, const void* rhs) -> int
    {
        Game::Entity arg1 = ((const AddStagedComponentCommand*)lhs)->entity;
        Game::Entity arg2 = ((const AddStagedComponentCommand*)rhs)->entity;
        return (arg1 > arg2) - (arg1 < arg2);
    };

    if (this->addStagedQueue.Size() == 0)
    {
        // early out if there are no staged components to add
        // avoid unnecessary sorting and iterating

        // An instance can be computable now even when nothing was added this frame, because it or its parent got an
        // instance by ManageEntities after it was queued.
        this->hierarchy->ResolvePending();
        return;
    }
    
    // Loop and copy the queue for each iteration, as the queue might reallocate while iterating due to OnInit adding new components
    // and we still want to add all component in a single frame
    while (!this->addStagedQueue.IsEmpty())
    {
        Util::Array<AddStagedComponentCommand> addCommands = this->addStagedQueue;
        // sort by entity, so we can batch add components cheaply
        addCommands.QuickSortWithFunc(sortFunc);
        
        // clear the add queue. this doesn't mean it's going to be empty after all OnInits have been executed, so we have to run another check
        this->addStagedQueue.Reset();

        // The chain indexes into the queue, so it goes with it. The components of this batch are in the
        // entity's table from here on, which is where they are read from
        for (IndexT i = 0; i < addCommands.Size(); i++)
        {
            Game::Entity const cmdEntity = addCommands[i].entity;
            if (cmdEntity.index < (IndexT)this->stagedHeads.Size())
                this->stagedHeads[cmdEntity.index] = InvalidIndex;
        }

        auto* currentCmd = addCommands.Begin();
        auto* end = addCommands.End();
        while (currentCmd != end)
        {
            Entity currentEntity = currentCmd->entity;
            auto* firstCmdOfEntity = currentCmd;
            SizeT numEntityCmds = 0;
            while (currentCmd != end && currentCmd->entity == currentEntity)
            {
                numEntityCmds++;
                currentCmd++;
            }
            AddStagedComponentsToEntity(currentEntity, firstCmdOfEntity, numEntityCmds);
        }
    }

    // release all memory of the staged components
    componentStageAllocator.Release();
    
    // An instance could not be computed when it was added because its components, or its parent's, were not in a
    // table yet. They are now, so resolve them
    this->hierarchy->ResolvePending();
}

//------------------------------------------------------------------------------
/**
*/
void
World::ExecuteRemoveComponentCommands()
{
    auto sortFunc = [](const void* lhs, const void* rhs) -> int
    {
        Game::Entity arg1 = ((const RemoveComponentCommand*)lhs)->entity;
        Game::Entity arg2 = ((const RemoveComponentCommand*)rhs)->entity;
        return (arg1 > arg2) - (arg1 < arg2);
    };

    if (this->removeComponentQueue.Size() == 0)
    {
        // early out
        return;
    }
    this->removeComponentQueue.QuickSortWithFunc(sortFunc);

    auto* currentCmd = this->removeComponentQueue.Begin();
    auto* end = this->removeComponentQueue.End();
    while (currentCmd != end)
    {
        Entity currentEntity = currentCmd->entity;
        auto* firstCmdOfEntity = currentCmd;
        SizeT numEntityCmds = 0;
        while (currentCmd->entity == currentEntity && currentCmd != end)
        {
            numEntityCmds++;
            currentCmd++;
        }
        RemoveComponentsFromEntity(currentEntity, firstCmdOfEntity, numEntityCmds);
    }

    removeComponentQueue.Clear();
}

//------------------------------------------------------------------------------
/**
*/
void
World::AddStagedComponentsToEntity(Entity entity, AddStagedComponentCommand* cmds, SizeT numCmds)
{
    // The entity was deleted after the components were staged, for example when the editor
    // rebuilds the world, so there is nothing to add them to
    if (!this->IsValid(entity))
    {
        return;
    }

    MemDb::TableSignature signature;

    if (this->HasInstance(entity))
    {
        EntityMapping const mapping = this->GetEntityMapping(entity);
        MemDb::Table const& tbl = this->db->GetTable(mapping.table);
        signature = tbl.GetSignature();
    }

    SizeT i;
    for (i = 0; i < numCmds; i++)
    {
        auto const* cmd = cmds + i;
        signature.SetBit(cmd->componentId);
    }

    MemDb::TableId newCategoryId = this->db->FindTable(signature);
    if (newCategoryId == MemDb::InvalidTableId)
    {
        EntityTableCreateInfo info;

        IndexT i = 0;
        if (this->HasInstance(entity))
        {
            EntityMapping const mapping = this->GetEntityMapping(entity);
            MemDb::Table const& tbl = this->db->GetTable(mapping.table);
            Util::Array<Game::ComponentId> const& cols = tbl.GetAttributes();
            info.components.SetSize(cols.Size() + numCmds);

            for (i = 0; i < cols.Size(); ++i)
            {
                info.components[i] = cols[i];
            }
        }
        else
        {
            info.components.SetSize(numCmds);
        }

        SizeT end = i + numCmds;
        IndexT cmdIndex = 0;
        for (; i < end; ++i, ++cmdIndex)
        {
            info.components[i] = cmds[cmdIndex].componentId;
        }

        newCategoryId = this->CreateEntityTable(info);
    }

    MemDb::RowId newInstance = this->Migrate(entity, newCategoryId);

    MemDb::Table& newTable = this->db->GetTable(newCategoryId);

    Game::HTransform* localTransform = nullptr;
    for (i = 0; i < numCmds; i++)
    {
        auto const* cmd = cmds + i;

        auto attrIndex = newTable.GetAttributeIndex(cmd->componentId);
        void* ptr = newTable.GetValuePointer(attrIndex, newInstance);
        Memory::Copy(cmd->data, ptr, cmd->dataSize);

        // The local transform is the component which puts an entity in the hierarchy and which names its parent,
        // so this is where an entity enters it. It cannot be computed when the command is queued, because the
        // instance did not exist then, and it is computed after the loop because the other components of the same
        // batch have to be in the table for the world transform to be computable
        if (cmd->componentId == Game::GetComponentId<Game::HTransform>())
        {
            localTransform = (Game::HTransform*)ptr;
        }
    }

    if (localTransform != nullptr)
    {
        this->hierarchy->Add(entity, localTransform->parent);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
World::RemoveComponentsFromEntity(Entity entity, RemoveComponentCommand* cmds, SizeT numCmds)
{
    // The entity was deleted after the removal was queued, which happens when a decay callback
    // queues a removal while the entity is being deallocated. The entity's components are already
    // decayed by the deallocation, so there is nothing left to remove
    if (!this->IsValid(entity) || !this->HasInstance(entity))
    {
        return;
    }

    EntityMapping const mapping = this->GetEntityMapping(entity);
    MemDb::Table& tbl = this->db->GetTable(mapping.table);
    MemDb::TableSignature signature = this->db->GetTable(mapping.table).GetSignature();

    SizeT i;
    for (i = 0; i < numCmds; i++)
    {
        auto const* cmd = cmds + i;
#if NEBULA_DEBUG
        n_assert2(
            signature.IsSet(cmd->componentId),
            "RemoveComponent: Tried to remove a component from an entity which does not have it in its table. A "
            "component which is only staged has no decay record, so it cannot be removed."
        );
#endif
        signature.ClearBit(cmd->componentId);
    }

    MemDb::TableId newCategoryId = this->db->FindTable(signature);
    if (newCategoryId == MemDb::InvalidTableId)
    {
        EntityTableCreateInfo info;
        auto const& attributes = tbl.GetAttributes();
        info.components.SetSize(attributes.Size() - numCmds);
        IndexT cIndex = 0;
        for (IndexT i = 0; i < attributes.Size(); ++i)
        {
            IndexT k = 0;
            for (k = 0; k < numCmds; k++)
            {
                // check if the component should remain in the entity
                if (attributes[i] == cmds[k].componentId)
                    break;
            }
            if (k == numCmds) // keep the component, otherwise discard it
                info.components[cIndex++] = attributes[i];
        }

        newCategoryId = this->CreateEntityTable(info);
    }

    for (i = 0; i < numCmds; i++)
    {
        auto const* cmd = cmds + i;
        this->DecayComponent(cmd->componentId, mapping.table, tbl.GetAttributeIndex(cmd->componentId), mapping.instance, entity);
    }

    this->Migrate(entity, newCategoryId);
}

//------------------------------------------------------------------------------
/**
*/
void*
World::GetInstanceBuffer(MemDb::TableId const tid, uint16_t partitionId, ComponentId const component)
{
    MemDb::Table& tbl = this->db->GetTable(tid);
    auto attrIndex = tbl.GetAttributeIndex(component);
#if NEBULA_DEBUG

    // If you hit this assert, it might be that you're trying to read a component that has been
    // staged, but not added to the table. In that case, read it through FindComponentData instead.
    n_assert_fmt(
        attrIndex != MemDb::ColumnIndex::Invalid(),
        "GetInstanceBuffer: Entity table does not have component with id '%i'!",
        component.id
    );
#endif
    return tbl.GetBuffer(partitionId, attrIndex);
}

//------------------------------------------------------------------------------
/**
*/
void*
World::GetColumnData(MemDb::TableId const tid, uint16_t partitionId, MemDb::ColumnIndex const columnIndex)
{
    MemDb::Table& tbl = this->db->GetTable(tid);
    return tbl.GetBuffer(partitionId, columnIndex);
}

//------------------------------------------------------------------------------
/**
*/
MemDb::RowId
World::GetInstance(Entity entity) const
{
    return this->GetEntityMapping(entity).instance;
}

//------------------------------------------------------------------------------
/**
*/
MemDb::TableId
World::CreateEntityTable(EntityTableCreateInfo const& info)
{
    // The owner and the transforms own the first column indices, fixed by their traits, and they
    // appear exactly once. An entity created this frame has no table yet when its components are
    // staged, and its transforms come in as added components along with the rest: prepending the
    // fixed columns over such a list used to count the transform columns twice.
    constexpr ushort NUM_PROPS = 256;
    ComponentId components[NUM_PROPS];

    const ComponentId ownerId = GetComponentId<Game::Entity>();
    const ComponentId positionId = GetComponentId<Game::Position>();
    const ComponentId orientationId = GetComponentId<Game::Orientation>();
    const ComponentId scaleId = GetComponentId<Game::Scale>();

    SizeT numComponents = 0;
    components[numComponents++] = ownerId;
    components[numComponents++] = positionId;
    components[numComponents++] = orientationId;
    components[numComponents++] = scaleId;
    for (IndexT i = 0; i < info.components.Size() && numComponents < NUM_PROPS - 1; i++)
    {
        ComponentId const component = info.components[i];
        if (component != ownerId && component != positionId && component != orientationId && component != scaleId)
        {
            components[numComponents++] = component;
        }
    }

    n_assert(numComponents < NUM_PROPS);

    MemDb::TableSignature const signature(components, numComponents);
    MemDb::TableId categoryId = this->db->FindTable(signature);
    if (categoryId != MemDb::TableId::Invalid())
    {
        return categoryId;
    }

    MemDb::TableCreateInfo tableInfo;
    tableInfo.name = info.name;
    tableInfo.numAttributes = numComponents;
    tableInfo.attributeIds = components;

    // Create an instance table
    categoryId = this->db->CreateTable(tableInfo);

    // "Prefilter" the processors with the new table (insert the table in the cache that accepts it)
    this->pipeline.CacheTable(categoryId, this->db->GetTable(categoryId).GetSignature());

    return categoryId;
}

//------------------------------------------------------------------------------
/**
*/
MemDb::RowId
World::AllocateInstance(Entity entity)
{
    return this->AllocateInstance(entity, this->defaultTableId);
}

//------------------------------------------------------------------------------
/**
*/
MemDb::RowId
World::AllocateInstance(Entity entity, MemDb::TableId table, Util::Blob const* const data)
{
    n_assert(this->IsValid(entity));
    n_assert(this->entityMap[entity.index].instance == MemDb::InvalidRow);

    if (entity.index < this->entityMap.Size() && this->entityMap[entity.index].instance != MemDb::InvalidRow)
    {
        n_warning("Entity already registered!\n");
        return MemDb::InvalidRow;
    }

    MemDb::Table& tbl = this->db->GetTable(table);

    MemDb::RowId instance = tbl.AddRow();

    this->entityMap[entity.index] = {table, instance};

#if _DEBUG
    n_assert(tbl.GetAttributeIndex(Game::GetComponentId<Game::Entity>()) == Game::Entity::Traits::fixed_column_index);
    n_assert(tbl.GetAttributeIndex(Game::GetComponentId<Game::Position>()) == Game::Position::Traits::fixed_column_index);
    n_assert(tbl.GetAttributeIndex(Game::GetComponentId<Game::Orientation>()) == Game::Orientation::Traits::fixed_column_index);
    n_assert(tbl.GetAttributeIndex(Game::GetComponentId<Game::Scale>()) == Game::Scale::Traits::fixed_column_index);
#endif

    if (data != nullptr)
    {
        tbl.DeserializeInstance(*data, instance);
    }

    // Set the owner of this instance.
    Game::Entity* owners = (Game::Entity*)tbl.GetBuffer(instance.partition, Game::Entity::Traits::fixed_column_index);
    owners[instance.index] = entity;

    if (this->entityCreatedCallback.IsValid())
        this->entityCreatedCallback(this, entity);

    return instance;
}

//------------------------------------------------------------------------------
/**
*/
void
World::InitializeInstance(Entity entity)
{
    EntityMapping const& mapping = this->entityMap[entity.index];
    this->InitializeInstance(entity, mapping.table, mapping.instance);
}

//------------------------------------------------------------------------------
/**
*/
void
World::InitializeInstance(Entity entity, MemDb::TableId tableId, MemDb::RowId row)
{
    n_assert(tableId != MemDb::InvalidTableId);
    n_assert(row != MemDb::InvalidRow);

    n_assert(this->IsValid(entity));

    MemDb::Table& tbl = this->db->GetTable(tableId);
    auto const& attributes = tbl.GetAttributes();

    const ComponentId localTransformId = Game::GetComponentId<Game::HTransform>();
    IndexT localTransformColumn = InvalidIndex;

    for (IndexT i = 4; i < attributes.Size(); i++) // skip first four, since they're always owner and TRS
    {
        if (attributes[i] == localTransformId)
            localTransformColumn = i;

        MemDb::Attribute* attr = MemDb::AttributeRegistry::GetAttribute(attributes[i]);
        ComponentInterface* cInterface;
        cInterface = static_cast<ComponentInterface*>(attr);

        if (cInterface->Init != nullptr)
        {
            void* data = tbl.GetValuePointer(i, row);
            cInterface->Init(this, entity, data);
        }
    }

    // An instance which gets its components by being copied rather than by a command enters the hierarchy here.
    if (localTransformColumn != InvalidIndex)
    {
        Game::HTransform* local = (Game::HTransform*)tbl.GetValuePointer(localTransformColumn, row);
        this->hierarchy->Add(entity, local->parent);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
World::FinalizeAllocate(Entity entity)
{
    n_assert(this->IsValid(entity));
    EntityMapping& mapping = this->entityMap[entity.index];
    if (this->componentInitializationEnabled)
    {
        this->InitializeInstance(entity, mapping.table, mapping.instance);
    }
}
//------------------------------------------------------------------------------
/**
*/
void
World::DeallocateInstance(MemDb::TableId table, MemDb::RowId instance, Entity entity)
{
    n_assert(instance != MemDb::InvalidRow);

    // migrate managed properies to decay buffers so that we can allow the managers
    // to clean up any externally allocated resources.
    Util::Array<ComponentId> const& componentIds = this->db->GetTable(table).GetAttributes();
    const MemDb::ColumnIndex numColumns = componentIds.Size();
    for (MemDb::ColumnIndex column = 0; column < numColumns.id; column.id++)
    {
        Game::ComponentId component = componentIds[column.id];
        this->DecayComponent(component, table, column, instance, entity);
    }

    this->db->GetTable(table).RemoveRow(instance);
}

//------------------------------------------------------------------------------
/**
*/
void
World::DeallocateInstance(Entity entity)
{
    n_assert(this->IsValid(entity));

    MemDb::TableId& table = this->entityMap[entity.index].table;
    MemDb::RowId& instance = this->entityMap[entity.index].instance;

    this->DeallocateInstance(table, instance, entity);

    table = MemDb::InvalidTableId;
    instance = MemDb::InvalidRow;
}

//------------------------------------------------------------------------------
/**
*/
MemDb::RowId
World::Migrate(Entity entity, MemDb::TableId newTableId)
{
    n_assert(this->IsValid(entity));
    n_assert(this->HasInstance(entity));
    EntityMapping mapping = this->GetEntityMapping(entity);
    MemDb::RowId newInstance =
        MemDb::Table::MigrateInstance(this->db->GetTable(mapping.table), mapping.instance, this->db->GetTable(newTableId), false);

    this->entityMap[entity.index] = {newTableId, newInstance};
    return newInstance;
}

//------------------------------------------------------------------------------
/**
    @param newInstances     Will be filled with the new instance ids in the destination table.
    @note   This assumes ALL entities in the entity array is of same table!
*/
void
World::Migrate(
    Util::Array<Entity> const& entities,
    MemDb::TableId fromTableId,
    MemDb::TableId newTableId,
    Util::FixedArray<MemDb::RowId>& newInstances
)
{
    if (newInstances.Size() != entities.Size())
    {
        newInstances.SetSize(entities.Size());
    }

    Util::Array<MemDb::RowId> instances;
    SizeT const num = entities.Size();
    instances.Reserve(num);

    for (auto entity : entities)
    {
        EntityMapping mapping = this->GetEntityMapping(entity);
#ifdef NEBULA_DEBUG
        n_assert(mapping.table == fromTableId);
#endif // NEBULA_DEBUG
        instances.Append(mapping.instance);
    }

    MemDb::Table::MigrateInstances(
        this->db->GetTable(fromTableId), instances, this->db->GetTable(newTableId), newInstances, false
    );

    // Defrag here to avoid entities existing in multiple tables
    this->Defragment(fromTableId);

    for (IndexT i = 0; i < num; i++)
    {
        this->entityMap[entities[i].index] = {newTableId, newInstances[i]};
    }
}

//------------------------------------------------------------------------------
/**
*/
void
World::MoveInstance(MemDb::Table::Partition* partition, MemDb::RowId from, MemDb::RowId to)
{
    Game::Entity fromEntity = ((Game::Entity*)partition->columns[Game::Entity::Traits::fixed_column_index])[from.index];
    Game::Entity toEntity = ((Game::Entity*)partition->columns[Game::Entity::Traits::fixed_column_index])[to.index];
    if (!this->IsValid(fromEntity))
    {
        // we need to add these instances new index to the to the freeids list, since it's been deleted.
        // the 'from' instance will be swapped with the 'to' instance, so we just add the 'to' id to the list;
        // and it will automatically be defragged
        partition->freeIds.Append(to.index);
    }
    else if (this->entityMap[fromEntity.index].table == this->entityMap[toEntity.index].table)
    {
        // just swap the instances
        this->entityMap[fromEntity.index].instance = to;
        this->entityMap[toEntity.index].instance = from;
    }
    else
    {
        // if the entities does not belong to the same table, only update the
        // instance of the one that has been moved.
        // This is most likely due to an entity migration
        this->entityMap[fromEntity.index].instance = to;
    }
}

//------------------------------------------------------------------------------
/**
*/
void
World::Defragment(MemDb::TableId tableId)
{
    if (!this->db->IsValid(tableId))
        return;

#if NEBULA_DEBUG
    MemDb::ColumnIndex ownerColumnId = this->db->GetTable(tableId).GetAttributeIndex(GetComponentId<Game::Entity>());
    n_assert(ownerColumnId == 0);
#endif
    // defragment the table. Any instances that has been deleted will be swap'n'popped,
    // which means we need to update the entity mapping.
    // The move callback is signaled BEFORE the swap has happened.
    UNUSED(SizeT)
    numErased = this->db->GetTable(tableId).Defragment(
        [this](MemDb::Table::Partition* partition, MemDb::RowId from, MemDb::RowId to)
        {
            this->MoveInstance(partition, from, to);
        }
    );
}

//------------------------------------------------------------------------------
/**
*/
void
World::SetComponentValue(Game::Entity entity, Game::ComponentId component, void* value, uint64_t size)
{
#if NEBULA_DEBUG
    n_assert2(
        size == MemDb::AttributeRegistry::TypeSize(component),
        "SetComponent: Provided value's type is not the correct size for the given ComponentId."
    );
#endif

    if (size == 0)
        return;

    byte* const valuePtr = this->FindComponentData(entity, component);
#if NEBULA_DEBUG
    n_assert2(valuePtr != nullptr, "SetComponent: Entity does not have the component, staged or in a table!");
#endif
    Memory::Copy(value, valuePtr, size);

    // A write which does not go through one of the transform specializations below has no way of knowing that the
    // component it wrote is a transform so we need to check it
    if (this->hierarchy->IsInHierarchy(entity))
    {
        if (component == Game::GetComponentId<Game::HTransform>())
        {
            // the write may name another parent (a script hanging an entity under another one), which relinks
            // it; with the same parent this only computes it, like a local transform write
            this->hierarchy->SetParent(entity, reinterpret_cast<Game::HTransform*>(valuePtr)->parent);
        }
        else if (component == Game::GetComponentId<Game::Position>() ||
                 component == Game::GetComponentId<Game::Orientation>() ||
                 component == Game::GetComponentId<Game::Scale>())
        {
            this->hierarchy->SetWorldTransform(entity);
        }
    }
}

//------------------------------------------------------------------------------
/**
*/
void
World::ReinitializeComponent(Game::Entity entity, Game::ComponentId component, void* value, uint64_t size)
{
#if NEBULA_DEBUG
    n_assert2(
        size == MemDb::AttributeRegistry::TypeSize(component),
        "ReinitializeComponent: Provided value's type is not the correct size for the given ComponentId."
    );
#endif

    EntityMapping mapping = this->GetEntityMapping(entity);

    MemDb::ColumnIndex const columnIndex = this->db->GetTable(mapping.table).GetAttributeIndex(component);

#if NEBULA_DEBUG
    n_assert2(
        columnIndex != MemDb::ColumnIndex::Invalid(),
        "ReinitializeComponent: Entity table does not have the component. A component which is only staged has no "
        "decay record, so it cannot be reinitialized. Write it through SetComponentValue instead."
    );
#endif

    // Decay the old component, this will allow managers to clean up any resources used before reinitializing
    this->DecayComponent(component, mapping.table, columnIndex, mapping.instance, entity);

    byte* const ptr = (byte*)this->GetInstanceBuffer(mapping.table, mapping.instance.partition, component);
    byte* valuePtr = ptr + (mapping.instance.index * size);
    Memory::Copy(value, valuePtr, size);

    if (this->componentInitializationEnabled)
    {
        MemDb::Attribute* attr = MemDb::AttributeRegistry::GetAttribute(component);
        ComponentInterface* cInterface;
        cInterface = static_cast<ComponentInterface*>(attr);

        if (cInterface->Init != nullptr)
        {
            // run initialization function if it exists.
            cInterface->Init(this, entity, valuePtr);
        }
    }

    if (component == Game::GetComponentId<Game::HTransform>())
    {
        Game::Entity parent = reinterpret_cast<Game::HTransform*>(valuePtr)->parent;
        this->hierarchy->Add(entity, parent);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
World::RenderDebug()
{
    Util::String str = Util::FourCC(this->hash.id).AsString();
    bool ascii = Util::String::IsAlNum(str[0]) && Util::String::IsAlNum(str[1]) && Util::String::IsAlNum(str[2]) && Util::String::IsAlNum(str[3]);
    
    ImGui::Text("World Hash: %s", ascii ? str.AsCharPtr() : Util::String::Hex(this->hash.id).AsCharPtr());
    ImGui::Separator();
    static bool showProcessors = true;
    ImGui::Checkbox("Show Frame Pipeline", &showProcessors);
    if (showProcessors)
    {
        ImGui::Text("Pipeline (?):");
        if (ImGui::IsItemHovered())
        {
            //ImGui::SetTooltip("Processors are executed _after_ feature units for each event.");
            ImGui::SetTooltip("The pipeline that makes up the frame.\nThis consists of multiple frame events, possibly bundled "
                              "in frame batches.");
        }

        auto const events = this->pipeline.GetFrameEvents();

        for (IndexT i = 0; i < events.Size(); i++)
        {
            ImGui::TextColored({0.8f, 0.4f, 0.8f, 1.0f}, "Event: %s", events[i]->name.Value());
            ImGui::SameLine();
            ImGui::Text(" | Order: %i", events[i]->order);

            auto const batches = events[i]->GetBatches();
            ImGui::Indent();
            for (IndexT b = 0; b < batches.Size(); b++)
            {
                auto const batch = batches[b];
                ImGui::TextColored({0.4f, 0.8f, 0.8f, 1.0f}, "Batch #%i", b);
                ImGui::SameLine();
                ImGui::Text(" | Order: %i", batch->order);
                ImGui::SameLine();
                ImGui::Text(" | Async: %s", batch->async ? "true" : "false");
                auto const processors = batch->GetProcessors();
                ImGui::Indent();
                for (IndexT p = 0; p < processors.Size(); p++)
                {
                    Game::Processor const* const processor = processors[p];
                    ImGui::TextColored({0.8f, 0.8f, 0.4f, 1.0f}, processor->name.AsCharPtr());
                    ImGui::SameLine();
                    ImGui::Text(" | Async: %s", processor->async ? "true" : "false");
                    ImGui::SameLine();
                    ImGui::TextColored({0.5, 0.5, 0.9f, 1.0f}, " | Filter : %i", processor->filter);
                    if (ImGui::IsItemHovered())
                    {
                        ImGui::Indent();
                        auto const compsInc = Game::ComponentsInFilter(processor->filter);
                        if (compsInc.Size() > 0)
                        {
                            ImGui::TextColored({0.1f, 0.8f, 0.1f, 1.0f}, "Includes entities with components:");
                            ImGui::BeginChild(1, ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * compsInc.Size()));
                            {
                                for (auto c : compsInc)
                                {
                                    const char* componentName = MemDb::AttributeRegistry::GetAttribute(c)->name.Value();
                                    ImGui::Selectable(componentName);
                                }
                                ImGui::EndChild();
                            }
                        }
                        auto const compsEx = Game::ExcludedComponentsInFilter(processor->filter);
                        if (compsEx.Size() > 0)
                        {
                            ImGui::TextColored({0.8, 0.2, 0.2, 1.0f}, "Excludes entities with components:");
                            ImGui::BeginChild(2, ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * compsEx.Size()));
                            {
                                for (auto c : compsEx)
                                {
                                    const char* componentName = MemDb::AttributeRegistry::GetAttribute(c)->name.Value();
                                    ImGui::Selectable(componentName);
                                }
                                ImGui::EndChild();
                            }
                        }
                        ImGui::Unindent();
                    }
#ifdef NEBULA_ENABLE_PROFILING
                    ImGui::SameLine();
                    ImGui::Text(" | [ %0.3fms ]", (float)(processor->timer.GetTime() * 1000.0));
#endif
                }
                ImGui::Unindent();
            }
            ImGui::Unindent();
        }
        /*
        auto PrintCallbackInfo = [](Game::World::CallbackInfo const& callback)
        {
            Game::ProcessorInfo const& info = Game::GameServer::Instance()->GetProcessorInfo(callback.handle);
            ImGui::Text(info.name.Value());
            ImGui::SameLine();
            ImGui::Text(" | Async: %s", info.async ? "true" : "false");
            ImGui::SameLine();
            ImGui::Text(" | Filter : %i", info.filter);
        };

        ImGui::TextDisabled("-- OnBeginFrame --");
        for (auto const& callback : this->onBeginFrameCallbacks)
            PrintCallbackInfo(callback);

        ImGui::TextDisabled("-- OnFrame --");
        for (auto const& callback : this->onFrameCallbacks)
            PrintCallbackInfo(callback);

        ImGui::TextDisabled("-- OnEndFrame --");
        for (auto const& callback : this->onEndFrameCallbacks)
            PrintCallbackInfo(callback);

        ImGui::TextDisabled("-- OnSave --");
        for (auto const& callback : this->onSaveCallbacks)
            PrintCallbackInfo(callback);

        ImGui::TextDisabled("-- OnLoad --");
        for (auto const& callback : this->onLoadCallbacks)
            PrintCallbackInfo(callback);

        ImGui::TextDisabled("-- OnActivate --");
        for (auto const& callback : this->onActivateCallbacks)
            PrintCallbackInfo(callback);
        */
        ImGui::Separator();
    }

    static bool listInactive = false;
    ImGui::Checkbox("List inactive instances", &listInactive);
    static bool showEntities = false;
    ImGui::Checkbox("Show Entity List", &showEntities);
    if (showEntities)
    {
        ImGui::Text("Entity map:");
        ImGui::BeginChild(
            "ScrollingRegion", ImVec2(0, -ImGui::GetFrameHeightWithSpacing()), false, ImGuiWindowFlags_HorizontalScrollbar
        );
        {
            for (uint entityIndex = 0; entityIndex < this->entityMap.Size(); entityIndex++)
            {
                Game::EntityMapping entityMapping = this->entityMap[entityIndex];
                
                if (!listInactive && (entityMapping.table == MemDb::InvalidTableId || entityMapping.instance == MemDb::InvalidRow))
                    continue;

                ImGui::BeginGroup();
                ImGui::Text("[%i] ", entityIndex);
                ImGui::SameLine();
                ImGui::TextColored(
                    {1, 0.3f, 0, 1},
                    "tid:%i, partition: %i, index: %i",
                    entityMapping.table.id,
                    entityMapping.instance.partition,
                    entityMapping.instance.index
                );
                if (entityMapping.table != MemDb::TableId::Invalid())
                {
                    ImGui::TextDisabled("- %s", this->db->GetTable(entityMapping.table).name.Value());
                    ImGui::EndGroup();
                    if (ImGui::IsItemHovered())
                    {
                        ImGui::BeginTooltip();
                        ImGui::TextDisabled("- %s", this->db->GetTable(entityMapping.table).name.Value());
                        MemDb::TableId const table = entityMapping.table;
                        MemDb::RowId const row = entityMapping.instance;

                        void* ownerBuffer = this->GetInstanceBuffer(table, row.partition, Game::Entity::Traits::fixed_column_index);
                        ownerBuffer = (byte*)ownerBuffer + (row.index * sizeof(Game::Entity));
                        Game::Entity owner = *(Game::Entity*)ownerBuffer;

                        ImGui::TextDisabled("Entity: %" PRIu64, (uint64_t)owner);
                        ImGui::TextDisabled("Entity.world: %" PRIu64, (uint64_t)owner.world);
                        ImGui::TextDisabled("Entity.reserved: %" PRIu64, (uint64_t)owner.reserved);
                        ImGui::TextDisabled("Entity.generation: %" PRIu64, (uint64_t)owner.generation);
                        ImGui::TextDisabled("Entity.index: %" PRIu64, (uint64_t)owner.index);

                        bool prevDebugState = Game::ComponentInspection::Instance()->debug;
                        Game::ComponentInspection::Instance()->debug = true;
                        auto const& components = this->db->GetTable(table).GetAttributes();
                        for (auto component : components)
                        {
                            Game::ComponentInterface* cInterface =
                                (Game::ComponentInterface*)MemDb::AttributeRegistry::GetAttribute(component);
                            if (cInterface->GetNumFields() == 0)
                            {
                                // Type is flag type, just print the name, and then continue
                                ImGui::Text("_flag_: %s", MemDb::AttributeRegistry::GetAttribute(component)->name.Value());
                                ImGui::Separator();
                                continue;
                            }
                            else
                            {
                                ImGui::Text(MemDb::AttributeRegistry::GetAttribute(component)->name.Value());
                            }
                            SizeT const typeSize = MemDb::AttributeRegistry::TypeSize(component);
                            void* data = this->GetInstanceBuffer(table, row.partition, component);
                            data = (byte*)data + (row.index * typeSize);

                            const ImGuiTableFlags flags = ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_Borders |
                                                        ImGuiTableFlags_RowBg | ImGuiTableFlags_Reorderable | ImGuiTableFlags_Hideable;
                            ImGui::PushID(row.index + 0xF23);
                            if (ImGui::BeginTable(MemDb::AttributeRegistry::GetAttribute(component)->name.Value(), 2, flags))
                            {
                                ImGui::TableSetupColumn("FieldName", ImGuiTableColumnFlags_WidthFixed);
                                ImGui::TableSetupColumn("FieldValue", ImGuiTableColumnFlags_WidthStretch);

                                ImGui::TableNextRow();
                                bool commitChange = false;
                                
                                Game::ComponentInspection::DrawInspector(owner, component, data, &commitChange);
                                ImGui::EndTable();
                                ImGui::Spacing();
                                ImGui::Spacing();
                                ImGui::Spacing();
                            }
                            ImGui::PopID();

                            ImGui::Separator();
                        }
                        Game::ComponentInspection::Instance()->debug = prevDebugState;
                        ImGui::EndTooltip();
                    }
                }
                else
                {
                    ImGui::EndGroup();
                    ImGui::TextDisabled("- ");
                }
                ImGui::Separator();
            }
        }
        ImGui::EndChild();
    }
}

//------------------------------------------------------------------------------
/**
*/
void
World::Override(World* src, World* dst)
{
    dst->entityMap = src->entityMap;
    dst->numEntities = src->numEntities;
    dst->pool = src->pool;
    dst->db = nullptr;
    dst->db = MemDb::Database::Create();
    src->db->Copy(dst->db);

    Game::Filter filter = Game::FilterBuilder().Including<Game::Entity>().Build();
    Game::Dataset data = dst->Query(filter);
    for (int v = 0; v < data.numViews; v++)
    {
        Game::Dataset::View const& view = data.views[v];
        Game::Entity* entities = (Game::Entity*)view.buffers[0];
        for (uint16_t i = 0; i < view.numInstances; ++i)
        {
            if (view.validInstances.IsSet(i))
            {
                entities[i].world = dst->worldId;
            }
        }
    }
    Game::DestroyFilter(filter);

    dst->PrefilterProcessors();
}

//------------------------------------------------------------------------------
/**
*/
FramePipeline&
World::GetFramePipeline()
{
    return this->pipeline;
}

//------------------------------------------------------------------------------
/**
*/
void
World::MarkAsModified(Game::Entity entity)
{
    EntityMapping mapping = this->GetEntityMapping(entity);
    MemDb::Table& table = this->db->GetTable(mapping.table);
    MemDb::Table::Partition* partition = table.GetPartition(mapping.instance.partition);
    partition->modifiedRows.SetBit(mapping.instance.index);
}

//------------------------------------------------------------------------------
/**
    @returns    Dataset with category table views.

    @note       The category table view buffer can be NULL if the filter contains
                a non-typed/flag component.
*/
Dataset
World::Query(Filter filter)
{
    //#if NEBULA_ENABLE_PROFILING
    //    //N_COUNTER_INCR("Calls to Game::Query", 1);
    //    N_SCOPE_ACCUM(QueryTime, EntitySystem);
    //#endif
    Util::Array<MemDb::TableId> tids = this->db->Query(GetInclusiveTableMask(filter), GetExclusiveTableMask(filter));

    return this->Query(filter, tids);
}

//------------------------------------------------------------------------------
/**
*/
Dataset
World::Query(Filter filter, Util::Array<MemDb::TableId>& tids)
{
    return Game::Query(this->db, tids, filter);
}

//------------------------------------------------------------------------------
/**
*/
template <>
Game::Position
World::GetComponent(Entity entity)
{
#if NEBULA_DEBUG
    n_assert2(
        !this->pipeline.IsRunningAsync(),
        "Getting components from entities while executing an async processor is currently not supported!"
    );
#endif

    // A value still staged is newer than the row, which holds the default until the queue runs: an Init run
    // while its entity's components are staged, a particle effect's or a physics actor's, reads where the
    // entity is placed rather than the origin
    const void* staged = this->FindStagedComponent(entity, Game::GetComponentId<Game::Position>());
    if (staged != nullptr)
    {
        return *(const Game::Position*)staged;
    }

    EntityMapping mapping = this->GetEntityMapping(entity);

    // This is a bit hacky, but we currently assume that position is always in column 1
    // This avoids a lookup that always evaluates to the same values anyways.
    MemDb::ColumnIndex const column = Game::Position::Traits::fixed_column_index;
    Game::Position* ptr = (Game::Position*)this->GetColumnData(mapping.table, mapping.instance.partition, column);
    return *(ptr + mapping.instance.index);
}

//------------------------------------------------------------------------------
/**
*/
template <>
Game::Orientation
World::GetComponent(Entity entity)
{
#if NEBULA_DEBUG
    n_assert2(
        !this->pipeline.IsRunningAsync(),
        "Getting components from entities while executing an async processor is currently not supported!"
    );
#endif

    // A value still staged is newer than the row, which holds the default until the queue runs: an Init run
    // while its entity's components are staged, a particle effect's or a physics actor's, reads where the
    // entity is placed rather than the origin
    const void* staged = this->FindStagedComponent(entity, Game::GetComponentId<Game::Orientation>());
    if (staged != nullptr)
    {
        return *(const Game::Orientation*)staged;
    }

    EntityMapping mapping = this->GetEntityMapping(entity);

    // This is a bit hacky, but we currently assume that orientation is always in column 2
    // This avoids a lookup that always evaluates to the same values anyways.
    MemDb::ColumnIndex const column = Game::Orientation::Traits::fixed_column_index;
    Game::Orientation* ptr = (Game::Orientation*)this->GetColumnData(mapping.table, mapping.instance.partition, column);
    return *(ptr + mapping.instance.index);
}

//------------------------------------------------------------------------------
/**
*/
template <>
Game::Scale
World::GetComponent(Entity entity)
{
#if NEBULA_DEBUG
    n_assert2(
        !this->pipeline.IsRunningAsync(),
        "Getting components from entities while executing an async processor is currently not supported!"
    );
#endif

    // A value still staged is newer than the row, which holds the default until the queue runs: an Init run
    // while its entity's components are staged, a particle effect's or a physics actor's, reads where the
    // entity is placed rather than the origin
    const void* staged = this->FindStagedComponent(entity, Game::GetComponentId<Game::Scale>());
    if (staged != nullptr)
    {
        return *(const Game::Scale*)staged;
    }

    EntityMapping mapping = this->GetEntityMapping(entity);

    // This is a bit hacky, but we currently assume that scale is always in column 3
    // This avoids a lookup that always evaluates to the same values anyways.
    MemDb::ColumnIndex const column = Game::Scale::Traits::fixed_column_index;
    Game::Scale* ptr = (Game::Scale*)this->GetColumnData(mapping.table, mapping.instance.partition, column);
    return *(ptr + mapping.instance.index);
}

//------------------------------------------------------------------------------
/**
*/
template <>
void
World::SetComponent(Entity entity, Game::Position const& value)
{
#if NEBULA_DEBUG
    n_assert2(
        !this->pipeline.IsRunningAsync(),
        "Settings components in arbitrary entities while executing an async processor is currently not supported!"
    );
#endif

    // A value still staged is copied over the row when the queue runs, so it is set as well, or this write
    // would be lost and GetComponent, which reads the staged value first, would not see it
    void* staged = this->FindStagedComponent(entity, Game::GetComponentId<Game::Position>());
    if (staged != nullptr)
    {
        *(Game::Position*)staged = value;
    }

    EntityMapping mapping = this->GetEntityMapping(entity);

    // This is a bit hacky, but we currently assume that position is always in column 1
    // This avoids a lookup that always evaluates to the same values anyways.
    MemDb::ColumnIndex const column = Game::Position::Traits::fixed_column_index;
    Game::Position* ptr = (Game::Position*)this->GetColumnData(mapping.table, mapping.instance.partition, column);
    *(ptr + mapping.instance.index) = value;

    if (this->hierarchy->IsInHierarchy(entity))
    {
        this->hierarchy->SetWorldTransform(entity);
    }
}

//------------------------------------------------------------------------------�
/**
*/
template <>
void
World::SetComponent(Entity entity, Game::Orientation const& value)
{
#if NEBULA_DEBUG
    n_assert2(
        !this->pipeline.IsRunningAsync(),
        "Settings components in arbitrary entities while executing an async processor is currently not supported!"
    );
#endif

    // A value still staged is copied over the row when the queue runs, so it is set as well, or this write
    // would be lost and GetComponent, which reads the staged value first, would not see it
    void* staged = this->FindStagedComponent(entity, Game::GetComponentId<Game::Orientation>());
    if (staged != nullptr)
    {
        *(Game::Orientation*)staged = value;
    }

    EntityMapping mapping = this->GetEntityMapping(entity);

    // This is a bit hacky, but we currently assume that orientation is always in column 2
    // This avoids a lookup that always evaluates to the same values anyways.
    MemDb::ColumnIndex const column = Game::Orientation::Traits::fixed_column_index;
    Game::Orientation* ptr = (Game::Orientation*)this->GetColumnData(mapping.table, mapping.instance.partition, column);
    *(ptr + mapping.instance.index) = value;

    if (this->hierarchy->IsInHierarchy(entity))
    {
        this->hierarchy->SetWorldTransform(entity);
    }
}

//------------------------------------------------------------------------------
/**
*/
template <>
void
World::SetComponent(Entity entity, Game::Scale const& value)
{
#if NEBULA_DEBUG
    n_assert2(
        !this->pipeline.IsRunningAsync(),
        "Settings components in arbitrary entities while executing an async processor is currently not supported!"
    );
#endif

    // A value still staged is copied over the row when the queue runs, so it is set as well, or this write
    // would be lost and GetComponent, which reads the staged value first, would not see it
    void* staged = this->FindStagedComponent(entity, Game::GetComponentId<Game::Scale>());
    if (staged != nullptr)
    {
        *(Game::Scale*)staged = value;
    }

    EntityMapping mapping = this->GetEntityMapping(entity);

    // This is a bit hacky, but we currently assume that scale is always in column 3
    // This avoids a lookup that always evaluates to the same values anyways.
    MemDb::ColumnIndex const column = Game::Scale::Traits::fixed_column_index;
    Game::Scale* ptr = (Game::Scale*)this->GetColumnData(mapping.table, mapping.instance.partition, column);
    *(ptr + mapping.instance.index) = value;

    if (this->hierarchy->IsInHierarchy(entity))
    {
        this->hierarchy->SetWorldTransform(entity);
    }
}

//------------------------------------------------------------------------------
/**
*/
template <>
void
World::SetComponent(Entity entity, Game::HTransform const& value)
{
#if NEBULA_DEBUG
    n_assert2(
        !this->pipeline.IsRunningAsync(),
        "Settings components in arbitrary entities while executing an async processor is currently not supported!"
    );
#endif

    EntityMapping mapping = this->GetEntityMapping(entity);
    MemDb::ColumnIndex const column = this->db->GetTable(mapping.table).GetAttributeIndex(Game::GetComponentId<Game::HTransform>());
    Game::HTransform* ptr = (Game::HTransform*)this->GetColumnData(mapping.table, mapping.instance.partition, column);
    *(ptr + mapping.instance.index) = value;

    this->hierarchy->SetLocalTransform(entity);
}

} // namespace Game
