//------------------------------------------------------------------------------
//  levelparser.cc
//  (C) 2024 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "levelparser.h"
#include "game/world.h"
#include "game/levelextension.h"
#include "util/tupleutility.h"
#include "util/blob.h"
#include "basegamefeature/managers/transformhierarchy.h"
#include "basegamefeature/components/basegamefeature.h"
#include "basegamefeature/components/position.h"
#include "basegamefeature/components/orientation.h"

using namespace Util;
using namespace Math;

namespace BaseGameFeature
{

__ImplementClass(BaseGameFeature::LevelParser, 'LVPR', Core::RefCounted);

//------------------------------------------------------------------------------
/**
*/
LevelParser::LevelParser()
{
    // empty
}

//------------------------------------------------------------------------------
/**
*/
LevelParser::~LevelParser()
{
    // empty
}

//------------------------------------------------------------------------------
/**
*/
void
LevelParser::SetWorld(Game::World* world)
{
    this->world = world;
}

//------------------------------------------------------------------------------
/**
*/
Util::Array<Game::Entity>
LevelParser::LoadJsonLevel(const Ptr<IO::JsonReader> & reader)
{
    if (this->world == nullptr || !reader.isvalid())
    {
        n_warning("LevelParser::LoadJsonLevel requires a world and a valid reader\n");
        return {};
    }

    reader->SetToRoot();
    if (!reader->SetToNode("/level"))
    {
        n_warning("LevelParser::LoadJsonLevel could not find the level root\n");
        return {};
    }

    int const levelversion = reader->GetInt("version");
    if (levelversion != 100)
    {
        n_warning("Unsupported level version: %d\n", levelversion);
        return {};
    }

    this->guidToEntity.Clear();
    this->invalidAttrs.Clear();
    this->pendingExtensions.Clear();

    auto& g2e = this->guidToEntity;
    Game::ComponentSerialization::OverrideType(
        Game::ComponentSerialization::ENTITY,
        [&g2e](Ptr<IO::JsonReader> const& reader, const char* name, void* data)
        {
            Util::Guid guid;
            reader->Get<Util::Guid>(guid, name);
            IndexT index = g2e.FindIndex(guid);
            // Make sure the entity is already setup.
            n_assert(index != InvalidIndex);
            *(Game::Entity*)data = g2e.ValueAtIndex(guid, index);
        },
        nullptr
    );

    this->BeginLoad();
    Util::Array<Game::Entity> entities;

    if (reader->SetToFirstChild("entities") && reader->SetToFirstChild())
    {
        // Load entities first so component entity references can resolve forwards.
        this->guidToEntity.BeginBulkAdd();
        do
        {
            if (reader->HasAttr("sub_scene"))
            {
                // Sub-scenes are reserved for future nested level support.
            }
            else
            {
                entities.Append(this->LoadEntity(reader));
            }
        } while (reader->SetToNextChild());
        this->guidToEntity.EndBulkAdd();

        // Deserialize components after every source GUID has a runtime entity.
        reader->SetToFirstChild();
        IndexT entityIndex = 0;
        do
        {
            if (!reader->HasAttr("sub_scene"))
            {
                this->LoadComponents(reader, entities[entityIndex]);
                this->LoadExtensions(reader, entities[entityIndex]);
                entityIndex++;
            }
        } while (reader->SetToNextChild());
    }

    if (!this->invalidAttrs.IsEmpty())
    {
        Util::String levelName;
        if (reader->HasStream())
        {
            levelName = reader->GetStream()->GetURI().LocalPath().ExtractFileName();
            levelName.StripFileExtension();
        }
        Util::String errorMessage;
        errorMessage.Format("\nInvalid components found in level '%s':\n", levelName.AsCharPtr());
        for (IndexT i = 0; i < invalidAttrs.Size(); i++)
        {
            errorMessage.Append("\t" + invalidAttrs[i] + "\n");
        }
        n_warning(errorMessage.AsCharPtr());
    }

    world->ExecuteAddComponentCommands();

    for (Game::Entity entity : entities)
    {
        this->CommitEntity(entity);
    }
    this->CommitLevel();

    // A child's world transform is worked out when its HTransform is set, which can be before its parent's
    // Position and Orientation are: the parent then counts as at the origin, unturned. Now that all of them are
    // in, every child is computed again from its local transform
    Ptr<Game::TransformHierarchy> hierarchy = this->world->GetHierarchy();
    for (Game::Entity entity : entities)
    {
        if (this->world->HasComponent<Game::HTransform>(entity))
        {
            hierarchy->SetLocalTransform(entity);
        }
    }

    // After the components, because an extension's data (a script property) can expect them on the entity
    this->ApplyExtensions();

    Game::ComponentSerialization::OverrideType(Game::ComponentSerialization::ENTITY, nullptr, nullptr);

    return entities;
}

//------------------------------------------------------------------------------
/**
*/
Game::Entity
LevelParser::LoadEntity(const Ptr<IO::JsonReader> & reader)
{
    Util::Guid guid = Util::Guid::FromString(reader->GetCurrentNodeName());
    
    Util::String entityName = reader->GetOptString("name", "unnamed_entity");

    Game::Entity entity = world->CreateEntity(true);
    
    this->AddEntity(entity, guid);
    this->SetName(entity, entityName);

    this->guidToEntity.Add(guid, entity);

    return entity;
}

//------------------------------------------------------------------------------
/**
*/
void
LevelParser::SetRootTransform(const Math::vec3& position, const Math::quat& orientation)
{
    this->hasRootTransform = true;
    this->rootPosition = position;
    this->rootOrientation = orientation;
}

//------------------------------------------------------------------------------
/**
    The components are read first and added together, so a root transform can be applied to the entity's
    Position and Orientation before the world sets any of them up: a model, light or particle effect then starts
    where the entity stands instead of at the file's origin.
*/
void
LevelParser::LoadComponents(const Ptr<IO::JsonReader>& reader, Game::Entity entity)
{
    Util::String entityName = reader->GetOptString("name", "unnamed_entity");

    if (reader->SetToFirstChild("components"))
    {
        Util::Array<Util::Tuple<Game::ComponentId, Util::Blob>> components;
        bool isRoot = true;
        uint numChildren = reader->CurrentSize();
        for (uint childIndex = 0; childIndex < numChildren; childIndex++)
        {
            Util::String const componentName = reader->GetChildNodeName(childIndex);
            Game::ComponentId componentId = Game::GetComponentId(componentName);
            if (componentId == Game::ComponentId::Invalid())
            {
                invalidAttrs.Append(entityName + " ->\t" + componentName);
                continue;
            }

            SizeT const typeSize = MemDb::AttributeRegistry::TypeSize(componentId);
            if (typeSize > 0)
            {
                Util::Blob componentData(MemDb::AttributeRegistry::DefaultValue(componentId), typeSize);
                Game::ComponentSerialization::Deserialize(reader, componentId, componentData.GetPtr());
                if (componentId == Game::GetComponentId<Game::HTransform>())
                {
                    isRoot = !world->IsValid(((Game::HTransform*)componentData.GetPtr())->parent);
                }
                components.Append(Util::MakeTuple(componentId, componentData));
            }
            else
            {
                components.Append(Util::MakeTuple(componentId, Util::Blob()));
            }
        }

        for (auto& [componentId, componentData] : components)
        {
            if (componentData.Size() == 0)
            {
                world->AddComponent(entity, componentId);
                continue;
            }
            if (this->hasRootTransform && isRoot)
            {
                if (componentId == Game::GetComponentId<Game::Position>())
                {
                    Math::vec3& p = *(Math::vec3*)componentData.GetPtr();
                    p = this->rootPosition + Math::rotate(this->rootOrientation, p);
                }
                else if (componentId == Game::GetComponentId<Game::Orientation>())
                {
                    Math::quat& q = *(Math::quat*)componentData.GetPtr();
                    q = this->rootOrientation * q;
                }
            }
            world->AddComponent(entity, componentId, componentData.GetPtr());
        }

        reader->SetToParent();
    }
}

//------------------------------------------------------------------------------
/**
    An entity's "extensions" node holds one node per level extension, which the editor writes for feature data
    the components can't hold (the script properties). The text is kept as the file has it and handed to the
    extension once every entity of the file exists, see ApplyExtensions.
*/
void
LevelParser::LoadExtensions(const Ptr<IO::JsonReader>& reader, Game::Entity entity)
{
    if (!reader->SetToFirstChild("extensions"))
        return;

    // Indexed, because SetToNextChild takes the cursor back to the parent when it runs out of siblings
    const IndexT numExtensions = (IndexT)reader->CurrentSize();
    for (IndexT i = 0; i < numExtensions; i++)
    {
        const Util::String key = reader->GetChildNodeName(i);
        if (reader->SetToNode(key))
        {
            PendingExtension pending;
            pending.entity = entity;
            pending.name = Util::StringAtom(key);
            pending.text = reader->GetRawJson();
            reader->SetToParent();
            if (!pending.text.IsEmpty())
                this->pendingExtensions.Append(pending);
        }
    }
    reader->SetToParent();
}

//------------------------------------------------------------------------------
/**
    Applies the extension text read from the file. A text names other entities by the file's guids, so each
    extension first gets the file's guid map, as "guid:entity;guid:entity", the way the editor hands it over.
    An extension this build doesn't have is skipped.
*/
void
LevelParser::ApplyExtensions()
{
    if (this->pendingExtensions.IsEmpty())
        return;

    Util::String pairs;
    for (auto it = this->guidToEntity.Begin(); it != this->guidToEntity.End(); it++)
    {
        if (!pairs.IsEmpty())
            pairs += ";";
        pairs += it.key->AsString();
        pairs += ":";
        pairs += Util::String::FromUInt64(uint64_t(*it.val));
    }

    const Util::Array<Game::LevelExtension>& extensions = Game::LevelExtensionRegistry::GetAllExtensions();
    for (IndexT i = 0; i < extensions.Size(); i++)
    {
        if (extensions[i].refContext != nullptr)
            extensions[i].refContext(pairs.AsCharPtr());
    }

    for (const PendingExtension& pending : this->pendingExtensions)
    {
        const Game::LevelExtension* extension = Game::LevelExtensionRegistry::GetExtension(pending.name);
        if (extension != nullptr && extension->apply != nullptr)
            extension->apply(pending.entity, pending.text.AsCharPtr());
    }
    this->pendingExtensions.Clear();
}

} // namespace BaseGameFeature
