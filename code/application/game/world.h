#pragma once
//------------------------------------------------------------------------------
/**
    @file world.h

    @copyright
    (C) 2021-2024 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "core/refcounted.h"
#include "core/ptr.h"
#include "entity.h"
#include "entitypool.h"
#include "component.h"
#include "memdb/tablesignature.h"
#include "util/dictionary.h"
#include "util/queue.h"
#include "category.h"
#include "processorid.h"
#include "processor.h"
#include "memory/arenaallocator.h"
#include "frameevent.h"
#include "util/delegate.h"
#include "util/fourcc.h"
#include "util/guid.h"
#include "util/hashtable.h"
#include "basegamefeature/components/basegamefeature.h"


namespace MemDb
{
class Database;
}
namespace Util
{
class Blob;
}

namespace Game
{

class TransformHierarchy;
class PackedScene;

/// returns a world by hash
World* GetWorld(WorldHash worldHash);
/// returns a world by id
World* GetWorld(WorldId worldId);

// which mode a world is currently running in. A processor only runs if its phase
// allows the mode the world is in.
enum WorldMode : uint8_t
{
    EditorMode = 0,   // world is not simulating
    PlayMode = 1,     // world is running gameplay
};

// returns the phase bit that corresponds to a world mode
inline ProcessorPhase
PhaseForMode(WorldMode mode)
{
    return mode == PlayMode ? PlayPhase : EditorPhase;
}

/// Called for every entity instance allocated in a world.
using EntityCreatedCallback = Util::Delegate<void(World*, Entity)>;

//------------------------------------------------------------------------------
/**
    One entity's text for one scene extension, as an authored file carried it. World::ExportScene
    writes these into a packed scene when a file's data is passed along, which keeps a scene's
    extension data even when this program never had the extension that produced the text.
*/
struct AuthoredExtensionData
{
    Game::Entity entity;
    Util::StringAtom name;
    Util::String text;
};

//------------------------------------------------------------------------------
/**
    What the file a world was made from knew that the world itself does not: the guid every entity
    was named by, and the extension texts the file carried. World::ExportScene needs this to write
    entity references that go through a packed scene: extension texts name entities by guid, and
    the guid map is what lets a runtime find the instantiated entity behind a guid again.
*/
struct SceneExportInfo
{
    Util::HashTable<Util::Guid, Game::Entity> guidToEntity;
    Util::Array<AuthoredExtensionData> authoredExtensions;
};

//------------------------------------------------------------------------------
/**
    @class Game::World

    @brief A container of entities, their components, and processors.
    
    @details Worlds can be identified by their hash, or their id. 
    
    A game world keeps track of: 
    
    @li Entities (Game::Entity)
    @li Components
    @li Processors (Game::Processor) 
    @li A game frame pipeline (Game::FramePipeline)

    Components are stored as columns in a database, while an entity maps to
    a row of multiple component columns, in a table. The database splits 
    entities based on their components, so all entities with the same
    components are stored in the same table. "Adding or removing" a
    component from an entity means moving it from one table to another.

    Processors are functions that process entity components data. They loop
    over all entities that fulfill some condition of having certain components
    or not, and runs a user defined processing function over this data.

    The game frame pipeline stores all the processor in order of execution.
*/
class World
{
public:
    // Generally, only the game server should create worlds
    World(WorldHash hash, WorldId id);
    ~World();

    /// Returns the world hash for this world.
    WorldHash GetWorldHash() const;
    /// Returns the world ID for this world. This corresponds to Game::Entity::world.
    WorldId GetWorldId() const;

    /// The transform hierarchy of this world. The world owns it, which is what lets the hierarchy read the
    /// component tables through it without knowing which world it was called from.
    Ptr<TransformHierarchy> GetHierarchy() const;

    /// Create a new empty entity
    Entity CreateEntity(bool immediate = true);
    /// Delete entity
    void DeleteEntity(Entity entity);

    /// Check if an entity ID is still valid.
    bool IsValid(Entity entity) const;
    /// Check if an entity has an instance. It might be valid, but not have received an instance just after it has been created.
    bool HasInstance(Entity entity) const;

    /// Returns the entity mapping of an entity
    EntityMapping GetEntityMapping(Entity entity) const;

    /// Number of entity ids currently allocated in this world
    SizeT GetNumEntities() const;

    /// Set the callback invoked for every entity instance allocated in this world.
    /// Pass an invalid delegate to clear it.
    void SetEntityCreatedCallback(EntityCreatedCallback const& callback);

    /// Call callback for every entity in the world that has an instance in the database.
    /// Freed indices and indices without an instance (deferred allocation) are skipped.
    void EnumerateEntities(EntityCreatedCallback const& callback);

    /// Create a component. This queues the component in a command buffer to be added later
    template <typename TYPE>
    TYPE* AddComponent(Entity entity);
    /// Add a component to an entity. This queues the component in a command buffer to be added later
    /// This version of AddComponent allows you to set the values of the component before the component is initialized.
    template <typename TYPE>
    void AddComponent(Entity entity, TYPE const& component);
    /// Queues a component to be added to the entity in a command buffer.
    void* AddComponent(Entity entity, ComponentId component);
    /// Queues a component with initial data, copied before component initialization.
    void* AddComponent(Entity entity, ComponentId component, const void* value);

    /// Check if entity has a specific component.
    template <typename TYPE>
    bool HasComponent(Entity entity) const;
    /// Check if entity has a specific component. (SLOW!)
    bool HasComponent(Entity entity, ComponentId component) const;

    /// The data of a component, read from the entity's table when it is there, otherwise from its chain of
    /// staged commands. Returns nullptr when the entity has neither. Returned pointer is not safe between frames!
    byte* FindComponentData(Entity entity, ComponentId component) const;
    
    /// Remove a component from an entity. Only a component which is in the entity's table can be removed,
    /// because decay runs through the decay record of the table column, and a staged component has none
    template <typename TYPE>
    void RemoveComponent(Entity entity);
    /// Remove a component from an entity. Only a component which is in the entity's table
    void RemoveComponent(Entity entity, ComponentId component);

    /// Set the value of an entitys component
    template <typename TYPE>
    void SetComponent(Entity entity, TYPE const& value);
    /// Get an entitys component
    template <typename TYPE>
    TYPE GetComponent(Entity entity);

    /// Mark an entity as modified in its table. This needs a row, so a change made to a component which is only
    /// staged cannot be recorded, and a processor built with OnlyModified() does not see it
    void MarkAsModified(Game::Entity entity);

    /// Query the entity database using specified filter set. This does NOT wait for resources to be available.
    Dataset Query(Filter filter);
    /// Query a subset of tables using a specified filter set. Modifies the tables array so that it only contains valid tables.
    /// This does NOT wait for resources to be available.
    Dataset Query(Filter filter, Util::Array<MemDb::TableId>& tids);

    /// Get a decay buffer for the given component
    ComponentDecayBuffer const GetDecayBuffer(ComponentId component);
    /// Put the value an entity's component holds into the component's decay buffer, the way
    /// removing it would, and leave the component on the entity. Replacing the value of a live
    /// component and initializing it again leaves what the old value's init made, a graphics entity,
    /// with nothing pointing at it, and this is what lets its manager clean it up. Only components
    /// flagged to decay have a buffer, the decay callbacks are not run.
    void DecayComponentValue(Entity entity, ComponentId component);

    /// preload a compiled scene that can be instantiated. 'scene:name.scn' is the one name both
    /// the editor and the game use: the assign points it at the authored folder in the editor and
    /// the compiled folder in the game, and preloading from it reads the '.nscn' file. Any other
    /// path is opened as it stands. While the same file is loaded and unchanged, preloading it
    /// again gives a reference to the same loaded scene rather than a second copy.
    Ptr<PackedScene> PreloadScene(Util::String const& path);
    /// drop a loaded scene from the world's lookup, so new preloads of that file read it fresh.
    /// References still held stay usable, and their scene goes away when the last of them does.
    /// Normal code does not call this: a preloaded scene unloads itself when the last reference
    /// to it goes, and a scene dropped here is only out of the lookup, not out from under anyone
    void UnloadScene(Ptr<PackedScene> const& scene);
    /// Export the world as a scene. The info carries what the file this world was made from held
    /// on top of the components: the guids its entities were named by, and their extension texts.
    /// Without it, exported scenes keep no entity references inside extension texts.
    bool ExportScene(Util::String const& path, SceneExportInfo const* info = nullptr);

    /// tell whoever mirrors this world's entities that this one exists. Paths that place entities
    /// without going through AllocateInstance (packed scene instantiation) have to say so here,
    /// or the mirrors never hear about them
    void NotifyEntityCreated(Entity entity);

    /// Get the frame pipeline
    FramePipeline& GetFramePipeline();

    /// Get the entity database. Be careful when directly modifying the database, as some information is only kept track of via the World.
    Ptr<MemDb::Database> GetDatabase();

    /// The table that entities with no components live in
    MemDb::TableId GetDefaultTableId() const;
    /// Maps entity index to its table and row. The array covers every index the pool has ever
    /// handed out, so an entry can be an invalid table and row for a freed or not yet instantiated entity.
    Util::Array<EntityMapping> const& GetEntityMap() const;
    /// The generation of every entity index, which with the index makes a valid entity id
    Util::Array<uint16_t> const& GetEntityGenerations() const;
    /// Number of entity instances waiting to be allocated at the end of the frame
    SizeT GetNumDeferredAllocations() const;
    /// Number of entity instances waiting to be deallocated at the end of the frame
    SizeT GetNumDeferredDeallocations() const;
    /// Number of components waiting to be added to entities in a command buffer
    SizeT GetNumStagedComponents() const;
    /// Number of components waiting to be removed from entities in a command buffer
    SizeT GetNumDeferredComponentRemovals() const;
    /// The components staged for an entity but not yet in its table. Empty when nothing is staged.
    Util::Array<ComponentId> GetStagedComponents(Entity entity) const;

    // -- Internal methods -- Use with caution! --

    /// Get instance of entity
    MemDb::RowId GetInstance(Entity entity) const;
    /// Set the value of a component by providing a pointer and type size
    void SetComponentValue(Entity entity, ComponentId component, void* value, uint64_t size);
    /// Set the value of a component by providing a pointer and type size, then reinitialize the component
    void ReinitializeComponent(Entity entity, ComponentId component, void* value, uint64_t size);
    /// Create a table in the entity database that has a specific set of components
    MemDb::TableId CreateEntityTable(EntityTableCreateInfo const& info);
    /// Copy src over dst without initializing components. This is extremely destructive.
    static void Override(World* src, World* dst);
    /// Allocate an entity id. Use this with caution!
    Entity AllocateEntityId();
    /// Deallocate an entity id. Use this with caution!
    void DeallocateEntityId(Entity entity);
    /// Allocate an entity instance in default (empty) table without initializing components. Use this with caution!
    MemDb::RowId AllocateInstance(Entity entity);
    /// Allocate an entity instance in a table without initializing components. Use this with caution!
    MemDb::RowId AllocateInstance(Entity entity, MemDb::TableId table, Util::Blob const* const data = nullptr);
    /// Initialize all components on an allocated entity instance.
    void InitializeInstance(Entity entity);
    /// Initialize all components using an already fetched table and row.
    void InitializeInstance(Entity entity, MemDb::TableId tableId, MemDb::RowId row);
    void FinalizeAllocate(Entity entity);
    /// Deallocate an entity instance. Use this with caution!
    void DeallocateInstance(MemDb::TableId table, MemDb::RowId instance, Entity entity);
    /// Deallocate an entity instance. Use this with caution!
    void DeallocateInstance(Entity entity);
    /// Defragment an entity table
    void Defragment(MemDb::TableId tableId);
    /// Get a pointer to the first instance of a component in a partition of an entity table. Use with caution!
    void* GetInstanceBuffer(MemDb::TableId const tableId, uint16_t partitionId, ComponentId const component);
    /// Get a pointer to the first instance of a column in a partition of an entity table. Use with caution!
    void* GetColumnData(MemDb::TableId const tableId, uint16_t partitionId, MemDb::ColumnIndex const column);
    /// dispatches all staged components to be added to entities
    void ExecuteAddComponentCommands();
    /// dispatches all staged components to be removed from entities
    void ExecuteRemoveComponentCommands();
    /// Disable if initialization of components is not required (ex. when running as editor db)
    bool componentInitializationEnabled = true;

    /// the mode this world is currently running in, which decides which processors execute
    WorldMode mode = PlayMode;

    // compiled scenes this world has loaded, by the name they were preloaded under. The entries
    // are not references: a scene takes its entry away when its last reference goes, and the
    // world takes all entries away when the world itself goes
    Util::Dictionary<Util::String, PackedScene*> loadedScenes;

    /// take a loaded scene out of the lookup, when the name it sits under still points at it
    void removeLoadedScene(PackedScene* scene);

    void RenderDebug();

private:
    friend class GameServer;
    friend class PackedScene;

    struct AllocateInstanceCommand
    {
        Game::Entity entity = Game::Entity::Invalid();
    };

    struct DeallocInstanceCommand
    {
        Game::Entity entity = Game::Entity::Invalid();
    };

    struct AddStagedComponentCommand
    {
        Game::Entity entity = Game::Entity::Invalid();
        ComponentId componentId = ComponentId::Invalid();
        SizeT dataSize = 0;
        void* data = nullptr;
        /// The next command staged for the same entity, or InvalidIndex. A staged component is not in the
        /// entity's table, so the chain is what answers for it until the queue runs
        IndexT next = InvalidIndex;
    };

    struct RemoveComponentCommand
    {
        Entity entity = Game::Entity::Invalid();
        ComponentId componentId = ComponentId::Invalid();
    };

    // These functions are called from game server
    void Start();
    void BeginFrame();
    void SimFrame();
    void EndFrame();
    void OnLoad();
    void OnSave();
    void ManageEntities();
    void Reset();
    void PrefilterProcessors();
    /// Clears all decay buffers. This is called by the game server automatically.
    void ClearDecayBuffers();

    /// Get total number of instances in an entity table
    SizeT GetNumInstances(MemDb::TableId tid);

    /// Migrate an entity from it's current table to a different table
    MemDb::RowId Migrate(Entity entity, MemDb::TableId newTable);
    /// Migrate an array of entities within the same table to a different table
    void Migrate(
        Util::Array<Entity> const& entities,
        MemDb::TableId fromTable,
        MemDb::TableId newTable,
        Util::FixedArray<MemDb::RowId>& newInstances
    );

    /// Copies the component to the decay table and runs its decay callback. The entity is the owner
    /// of the component, which is what allows the callback to touch anything related to it
    void DecayComponent(ComponentId component, MemDb::TableId tableId, MemDb::ColumnIndex column, MemDb::RowId instance, Entity entity);
    /// Copies a component value to the component's decay buffer
    void AppendToDecayBuffer(ComponentId component, const void* value);

    ///  Move a instance/row within a partition
    void MoveInstance(MemDb::Table::Partition* partition, MemDb::RowId from, MemDb::RowId to);

    /// Adds all components in cmds to entity 
    void AddStagedComponentsToEntity(Entity entity, AddStagedComponentCommand* cmds, SizeT numCmds);
    /// Removes all components in cmds from entity
    void RemoveComponentsFromEntity(Entity entity, RemoveComponentCommand* cmds, SizeT numCmds);

    /// Stage a component for an entity and put it on the entity's chain of staged commands
    void* StageComponent(Entity entity, ComponentId component, const void* value, SizeT typeSize);
    /// The first command on the entity's chain of staged commands, or InvalidIndex
    IndexT StagedHead(Entity entity) const;
    /// A component on the entity's chain of staged commands, or nullptr
    void* FindStagedComponent(Entity entity, ComponentId component) const;

    /// used to allocate entity ids for this world
    EntityPool pool;
    /// Number of entities alive
    SizeT numEntities;
    /// Callback invoked for every entity instance allocated in this world
    EntityCreatedCallback entityCreatedCallback;
    /// maps entity index to table+row pair
    Util::Array<EntityMapping> entityMap;
    /// the first staged command per entity index. Read by HasComponent and GetComponent for a component that
    /// is staged and therefore not in the entity's table yet
    Util::Array<IndexT> stagedHeads;
    /// contains all entity instances
    Ptr<MemDb::Database> db;
    /// world hash
    WorldHash hash;
    /// world id
    WorldId worldId;
    /// Stores all deferred allocation commands
    Util::Queue<AllocateInstanceCommand> allocQueue;
    /// Stores all deferred deallocation commands
    Util::Queue<DeallocInstanceCommand> deallocQueue;
    /// Stores all deferred add staged component commands
    Util::Array<AddStagedComponentCommand> addStagedQueue;
    /// Stores all deferred remove component commands
    Util::Array<RemoveComponentCommand> removeComponentQueue;
    /// Allocator for staged components
    Memory::ArenaAllocator<4096_KB> componentStageAllocator;
    /// The transform hierarchy of the entities in this world
    Ptr<TransformHierarchy> hierarchy;
    /// Set to true if the caches for the frame pipeline are valid
    bool cacheValid = false;
    /// The frame pipeline for this world
    FramePipeline pipeline;
    /// The default table that empty entities are instantiated into
    MemDb::TableId defaultTableId;
    /// Contains all the component decay buffers. Lookup directly via ComponentId
    Util::FixedArray<ComponentDecayBuffer> componentDecayTable;
};

//------------------------------------------------------------------------------
/**
*/
inline WorldHash
World::GetWorldHash() const
{
    return this->hash;
}

//------------------------------------------------------------------------------
/**
*/
inline WorldId
World::GetWorldId() const
{
    return this->worldId;
}

//------------------------------------------------------------------------------
/**
*/
inline MemDb::TableId
World::GetDefaultTableId() const
{
    return this->defaultTableId;
}

//------------------------------------------------------------------------------
/**
*/
inline Util::Array<EntityMapping> const&
World::GetEntityMap() const
{
    return this->entityMap;
}

//------------------------------------------------------------------------------
/**
*/
inline Util::Array<uint16_t> const&
World::GetEntityGenerations() const
{
    return this->pool.generations;
}

//------------------------------------------------------------------------------
/**
*/
inline SizeT
World::GetNumDeferredAllocations() const
{
    return this->allocQueue.Size();
}

//------------------------------------------------------------------------------
/**
*/
inline SizeT
World::GetNumDeferredDeallocations() const
{
    return this->deallocQueue.Size();
}

//------------------------------------------------------------------------------
/**
*/
inline SizeT
World::GetNumStagedComponents() const
{
    return this->addStagedQueue.Size();
}

//------------------------------------------------------------------------------
/**
*/
inline SizeT
World::GetNumDeferredComponentRemovals() const
{
    return this->removeComponentQueue.Size();
}

//------------------------------------------------------------------------------
/**
    Walks the entity's chain of staged commands. A staged component is not in the
    entity's table yet, it is added when the command queue runs.
*/
inline Util::Array<ComponentId>
World::GetStagedComponents(Entity entity) const
{
    Util::Array<ComponentId> staged;
    if (entity.index >= (uint64_t)this->stagedHeads.Size())
    {
        return staged;
    }

    IndexT idx = this->stagedHeads[entity.index];
    while (idx != InvalidIndex)
    {
        staged.Append(this->addStagedQueue[idx].componentId);
        idx = this->addStagedQueue[idx].next;
    }
    return staged;
}

//------------------------------------------------------------------------------
/**
*/
template <typename TYPE>
inline void
World::SetComponent(Entity entity, TYPE const& value)
{
#if NEBULA_DEBUG
    n_assert2(
        !this->pipeline.IsRunningAsync(),
        "Settings components in arbitrary entities while executing an async processor is currently not supported!"
    );
#endif

#if NEBULA_DEBUG
    n_assert2(
        sizeof(TYPE) == MemDb::AttributeRegistry::TypeSize(Game::GetComponentId<TYPE>()),
        "SetComponent: Provided value's type is not the correct size for the given ComponentId."
    );
#endif

    TYPE* ptr = reinterpret_cast<TYPE*>(FindComponentData(entity, GetComponentId<TYPE>()));
#if NEBULA_DEBUG
    n_assert2(ptr != nullptr, "SetComponent: Entity does not have the component, staged or in a table!");
#endif
    *ptr = value;
}

//------------------------------------------------------------------------------
/**
*/
template <typename TYPE>
inline TYPE
World::GetComponent(Entity entity)
{
#if NEBULA_DEBUG
    n_assert2(
        !this->pipeline.IsRunningAsync(),
        "Getting components from entities while executing an async processor is currently not supported!"
    );
#endif

#if NEBULA_DEBUG
    n_assert2(
        sizeof(TYPE) == MemDb::AttributeRegistry::TypeSize(Game::GetComponentId<TYPE>()),
        "GetComponent: Provided value's type is not the correct size for the given ComponentId."
    );
#endif
    Game::ComponentId const id = Game::GetComponentId<TYPE>();

    byte* data = this->FindComponentData(entity, id);
#if NEBULA_DEBUG
    n_assert2(data != nullptr, "GetComponent: Entity does not have the component, staged or in a table!");
#endif
    return *(TYPE*)data;
}

//------------------------------------------------------------------------------
/**
*/
template <typename TYPE>
inline void
World::RemoveComponent(Entity entity)
{
#if NEBULA_DEBUG
    n_assert2(
        !this->pipeline.IsRunningAsync(),
        "Removing components from entities while executing an async processor is currently not supported!"
    );
#endif
    RemoveComponentCommand cmd = {
        .entity = entity,
        .componentId = Game::GetComponentId<TYPE>(),
    };
    this->removeComponentQueue.Append(cmd);
}

//------------------------------------------------------------------------------
/**
*/
template <typename TYPE>
inline bool
World::HasComponent(Game::Entity entity) const
{
    return this->HasComponent(entity, Game::GetComponentId<TYPE>());
}

//------------------------------------------------------------------------------
/**
*/
template <typename TYPE>
inline TYPE*
World::AddComponent(Entity entity)
{
    /*
        We could possibly support this by either having thread local allocators and
        staged queues and gathering after the processors have finished (must clear
        allocators by issuing a separate job for this at the end of the frame), or by
        just introducing a simple mutex.
    */
#if NEBULA_DEBUG
    n_assert2(
        !this->pipeline.IsRunningAsync(), "Adding component to entities while in an async processor is currently not supported!"
    );
#endif
    Game::ComponentId id = Game::GetComponentId<TYPE>();
#if NEBULA_DEBUG
    n_assert(MemDb::AttributeRegistry::TypeSize(id) == sizeof(TYPE));
    //n_assert(!this->HasComponent<TYPE>(entity));
#endif
    TYPE* data = (TYPE*)this->StageComponent(entity, id, nullptr, sizeof(TYPE));

    MemDb::Attribute* attr = MemDb::AttributeRegistry::GetAttribute(id);
    ComponentInterface* cInterface;
    cInterface = static_cast<ComponentInterface*>(attr);

    if (this->componentInitializationEnabled && cInterface->Init != nullptr)
    {
        // run initialization function if it exists.
        cInterface->Init(this, entity, data);
    }

    return data;
}

//------------------------------------------------------------------------------
/**
*/
template <typename TYPE>
inline void
World::AddComponent(Entity entity, TYPE const& component)
{
#if NEBULA_DEBUG
    n_assert2(
        !this->pipeline.IsRunningAsync(), "Adding component to entities while in an async processor is currently not supported!"
    );
#endif
    Game::ComponentId id = Game::GetComponentId<TYPE>();
#if NEBULA_DEBUG
    n_assert(MemDb::AttributeRegistry::TypeSize(id) == sizeof(TYPE));
    //n_assert(!this->HasComponent<TYPE>(entity));
#endif
    TYPE* data = (TYPE*)this->StageComponent(entity, id, &component, sizeof(TYPE));

    MemDb::Attribute* attr = MemDb::AttributeRegistry::GetAttribute(id);
    ComponentInterface* cInterface;
    cInterface = static_cast<ComponentInterface*>(attr);

    if (this->componentInitializationEnabled && cInterface->Init != nullptr)
    {
        // run initialization function if it exists.
        cInterface->Init(this, entity, data);
    }
}

template <>
Game::Position World::GetComponent(Entity entity);
template <>
Game::Orientation World::GetComponent(Entity entity);
template <>
Game::Scale World::GetComponent(Entity entity);

template <>
void World::SetComponent(Entity entity, Game::Position const&);
template <>
void World::SetComponent(Entity entity, Game::Orientation const&);
template <>
void World::SetComponent(Entity entity, Game::Scale const&);

/// The local transform is the component which puts an entity in the transform hierarchy, which is why a write of it
/// has to reach the instances below it
template <>
void World::SetComponent(Entity entity, Game::HTransform const&);

} // namespace Game
