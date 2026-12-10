//------------------------------------------------------------------------------
//  entitysystemtest.cc
//  (C) 2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "stdneb.h"
#include "entitysystemtest.h"
#include "basegamefeature/packedscene.h"
#include "framesync/framesynctimer.h"
#include "profiling/profiling.h"
#include "game/gameserver.h"
#include "game/sceneextension.h"
#include "testcomponents.h"
#include "io/ioserver.h"
#include "basegamefeature/components/position.h"
#include "basegamefeature/components/orientation.h"
#include "basegamefeature/components/scale.h"

using namespace Game;
using namespace Math;
using namespace Util;

namespace Test
{

static int numFramesExecuted = 0;

//------------------------------------------------------------------------------

__ImplementClass(Test::EntitySystemTest, 'GEST', Test::TestCase);

//------------------------------------------------------------------------------
//
//  A scene extension used by the packed scene test, standing in for the real
//  extensions like nsharp's script properties. Its text names another entity in
//  the file by guid: capture hands the text over when the scene is exported,
//  refContext receives the file's guid map when a packed scene is instantiated,
//  and apply resolves the guid and records what it found, which is what the
//  test asserts on.
//
//------------------------------------------------------------------------------

// one apply call, recorded as it happened
struct TestExtensionCall
{
    Game::Entity entity;          // the entity the text was applied to
    Game::Entity resolvedTarget;  // what the text's guid resolved to
    uint32_t targetHealth;        // TestHealth value read from the resolved entity
};

static Util::Array<TestExtensionCall> testExtensionCalls;
static Util::HashTable<Game::Entity, Util::String> testExtensionTexts;    // what capture hands out, set up before export
static Util::Dictionary<Util::String, Game::Entity> testExtensionGuidMap; // what refContext received
static Game::World* testExtensionWorld = nullptr;                         // the world being instantiated into

//------------------------------------------------------------------------------
/**
*/
void
TestExtensionCapture(Game::Entity entity, Util::String& out)
{
    IndexT const index = testExtensionTexts.FindIndex(entity);
    if (index != InvalidIndex)
        out = testExtensionTexts.ValueAtIndex(entity, index);
}

//------------------------------------------------------------------------------
/**
*/
void
TestExtensionRefContext(const char* pairs)
{
    // the map arrives as "guid:entityId" pairs separated by ';'
    testExtensionGuidMap.Clear();
    Util::String s(pairs);
    IndexT pos = 0;
    while (pos < (IndexT)s.Length())
    {
        IndexT const found = s.FindCharIndex(';', pos);
        IndexT const pairEnd = found == InvalidIndex ? (IndexT)s.Length() : found;
        IndexT const sep = s.FindCharIndex(':', pos);
        if (sep != InvalidIndex && sep < pairEnd)
        {
            Util::String guid = s.ExtractRange(pos, sep - pos);
            Game::Entity entity(s.ExtractRange(sep + 1, pairEnd - sep - 1).AsUInt64());
            testExtensionGuidMap.Add(guid, entity);
        }
        pos = pairEnd + 1;
    }
}

//------------------------------------------------------------------------------
/**
*/
void
TestExtensionApply(Game::Entity entity, const char* text)
{
    // the text names its target entity by guid; resolving it must find the entity the file put
    // on that guid's row
    TestExtensionCall call;
    call.entity = entity;
    call.resolvedTarget = Game::Entity::Invalid();
    call.targetHealth = 0;

    Util::String s(text);
    // the text carries one "target" field whose value names an entity by guid; the guid is read
    // as the quoted token following the key, which is the same whether the text came from a
    // capture or from a file as-is
    IndexT const key = s.FindStringIndex("target");
    if (key != InvalidIndex)
    {
        IndexT const colon = s.FindCharIndex(':', key + 6);
        IndexT const quote = colon != InvalidIndex ? s.FindCharIndex('"', colon + 1) : InvalidIndex;
        IndexT const quoteEnd = quote != InvalidIndex ? s.FindCharIndex('"', quote + 1) : InvalidIndex;
        if (colon != InvalidIndex && quote != InvalidIndex && quoteEnd != InvalidIndex)
        {
            Util::String guid = s.ExtractRange(quote + 1, quoteEnd - quote - 1);

            IndexT const index = testExtensionGuidMap.FindIndex(guid);
            if (index != InvalidIndex)
            {
                call.resolvedTarget = testExtensionGuidMap.ValueAtIndex(index);
                if (testExtensionWorld != nullptr && testExtensionWorld->HasComponent<TestHealth>(call.resolvedTarget))
                    call.targetHealth = testExtensionWorld->GetComponent<TestHealth>(call.resolvedTarget).value;
            }
        }
    }
    testExtensionCalls.Append(call);
}

void
StepFrame()
{
#if NEBULA_ENABLE_PROFILING
    Profiling::ProfilingNewFrame();
#endif
    Game::GameServer::Instance()->OnBeginFrame();
    Game::GameServer::Instance()->OnFrame();
    Game::GameServer::Instance()->OnEndFrame();
}

//--------------------------------------------------------------------------
/**
*/
Game::Entity CreatePlayerEntity(Game::World* world)
{
    Game::Entity entity = world->CreateEntity();
    world->AddComponent<TestHealth>(entity);
    world->AddComponent<TestStruct>(entity);
    world->AddComponent<TestEmptyStruct>(entity);
    return entity;
}

//--------------------------------------------------------------------------
/**
*/
Game::Entity CreateEnemyEntity(Game::World* world)
{
    Game::Entity entity = world->CreateEntity();
    world->AddComponent<TestHealth>(entity);
    world->AddComponent<TestVec4>(entity);
    world->AddComponent<TestStruct>(entity);
    return entity;
}

//--------------------------------------------------------------------------
/**
*/
Game::Entity CreateAsyncTestEntity(Game::World* world)
{
    Game::Entity entity = world->CreateEntity();
    world->AddComponent<TestHealth>(entity);
    world->AddComponent<TestStruct>(entity);
    world->AddComponent<TestEmptyStruct>(entity);
    world->AddComponent<TestAsyncComponent>(entity);
    return entity;
}

//------------------------------------------------------------------------------
/**
    @todo   this test should be more thorough and make sure that instances retain
            the correct data after shuffeling around (deletion, creation, defrag etc.)
*/
// counts the entity-created notices a packed scene instantiation gives the world it places into:
// instantiation skips AllocateInstance, and the world's mirror of entities only learns about
// entities through those notices
static SizeT entityCreatedNotifyCount = 0;
static void CountEntityCreated(Game::World*, Game::Entity)
{
    entityCreatedNotifyCount++;
}

void
EntitySystemTest::Run()
{    
#if NEBULA_ENABLE_PROFILING
    Profiling::ProfilingRegisterThread();
#endif
    bool setupFrameSync = !FrameSync::FrameSyncTimer::HasInstance();
    Ptr<FrameSync::FrameSyncTimer> t;
    if (setupFrameSync)
    {
        t = FrameSync::FrameSyncTimer::Create();
        t->Setup();
    }
    else
    {
        t = FrameSync::FrameSyncTimer::Instance();
    }

    World* world = Game::GetWorld(WORLD_DEFAULT);

    for (int i = 0; i < 500; i++)
    {
        Entity player = CreatePlayerEntity(world);
    }

    Util::Array<Entity> enemies;
    for (int i = 0; i < 500; i++)
    {
        Entity enemy = CreateEnemyEntity(world);
        enemies.Append(enemy);
    }

    StepFrame();

    for (int i = 0; i < 200; i++)
    {
        world->DeleteEntity(enemies[i]);
    }

    int i;
    for (i = 0; i < 100; i++)
    {
        StepFrame();

        if (i % 5 == 1)
        {
            world->DeleteEntity(enemies[i + 200]);
        }
    }

    // Delete all entities
    for (auto e : enemies)
    {
        if (world->IsValid(e))
            world->DeleteEntity(e);
    }

    // Run a frame
    StepFrame();

    Util::Queue<Game::Entity> queue;
    for (int i = 0; i < 10; i++)
    {
        Entity enemy = CreateEnemyEntity(world);
        queue.Enqueue(enemy);
    }

    // Run a frame with new entities
    StepFrame();

    // Delete entities from front
    for (int i = 0; i < 5; i++)
    {
        auto e = queue.Dequeue();
        world->DeleteEntity(e);
    }

    // run a frame
    StepFrame();

    // Delete all
    while (!queue.IsEmpty())
    {
        auto e = queue.Dequeue();
        world->DeleteEntity(e);
    }

    // run a frame
    StepFrame();

    Util::Stack<Game::Entity> stack;
    for (int i = 0; i < 10; i++)
    {
        Entity enemy = CreateEnemyEntity(world);
        stack.Push(enemy);
    }

    // run a frame
    StepFrame();

    // Delete entities from back
    for (int i = 0; i < 5; i++)
    {
        auto e = stack.Pop();
        world->DeleteEntity(e);
    }

    // run a frame
    StepFrame();

    // Delete all
    while (!stack.IsEmpty())
    {
        auto e = stack.Pop();
        world->DeleteEntity(e);
    }

    // run a frame
    StepFrame();

    Game::Entity entities[10] = {
        CreatePlayerEntity(world),
        CreatePlayerEntity(world),
        CreatePlayerEntity(world),
        CreatePlayerEntity(world),
        CreatePlayerEntity(world),
        CreatePlayerEntity(world),
        CreatePlayerEntity(world),
        CreatePlayerEntity(world),
        CreatePlayerEntity(world),
        CreatePlayerEntity(world)
    };

    // run a frame
    StepFrame();

    // Delete the last entity only
    world->DeleteEntity(entities[9]);

    // run a frame
    StepFrame();

    // Delete the last entity, and also another entity. This will cause
    // the entity to swap place with an invalid instance, which SHOULD be OK
    world->DeleteEntity(entities[8]);
    world->DeleteEntity(entities[4]);

    // run a frame
    StepFrame();

    VERIFY(true);

    // Test managed properties
    {
        ComponentId decayComponentId = Game::GetComponentId<DecayTestComponent>();
        
        Game::Entity enemies[] = {
            CreateEnemyEntity(world),
            CreateEnemyEntity(world),
            CreateEnemyEntity(world),
            CreateEnemyEntity(world),
            CreateEnemyEntity(world),
        };

        // All entities should have these components
        VERIFY(world->HasComponent<Game::Entity>(enemies[0]));
        VERIFY(world->HasComponent<Game::Position>(enemies[0]));
        VERIFY(world->HasComponent<Game::Orientation>(enemies[0]));
        VERIFY(world->HasComponent<Game::Scale>(enemies[0]));

        {
            VERIFY(
                world->GetDatabase()->GetTable(world->GetEntityMapping(enemies[0]).table).GetNumRows() ==
                5
            );
        }

        world->AddComponent<DecayTestComponent>(enemies[0]);
        world->AddComponent<DecayTestComponent>(enemies[1]);
        world->AddComponent<DecayTestComponent>(enemies[2]);

        // add components are always delayed, thus step one frame to make sure they're created properly and the entity has been migrated
        StepFrame();

        {
            VERIFY(
                world->GetDatabase()->GetTable(world->GetEntityMapping(enemies[0]).table).GetNumRows() ==
                3
            );
        }

        StepFrame();

        // delete an entity
        world->DeleteEntity(enemies[2]);

        StepFrame();

        {
            MemDb::TableId tid = world->GetEntityMapping(enemies[0]).table;
            VERIFY(world->GetDatabase()->GetTable(tid).GetNumRows() == 2);
        }

        StepFrame();

        {
            MemDb::TableId tid = world->GetEntityMapping(enemies[0]).table;
            VERIFY(world->GetDatabase()->GetTable(tid).GetNumRows() == 2);
        }
    }

    StepFrame();

    {
        Game::FilterBuilder::FilterCreateInfo filterInfo;
        filterInfo.inclusive[0] = Game::GetComponentId("Test.TestHealth");
        filterInfo.access[0] = Game::AccessMode::READ;
        filterInfo.inclusive[1] = Game::GetComponentId("Test.TestStruct");
        filterInfo.access[1] = Game::AccessMode::WRITE;
        filterInfo.numInclusive = 2;
        Game::Filter filter = Game::FilterBuilder::CreateFilter(filterInfo);

        Game::Dataset set = world->Query(filter);

        for (int v = 0; v < set.numViews; v++)
        {
            Game::Dataset::View const& view = set.views[v];
            TestHealth* healths = (TestHealth*)view.buffers[0];
            TestStruct* strs = (TestStruct*)view.buffers[1];

            for (IndexT i = 0; i < view.numInstances; ++i)
            {
                TestHealth& h = healths[i];
                TestStruct& s = strs[i];

                VERIFY(s.foo == 1);
                s.foo = h.value;
            }
        }

        Game::DestroyFilter(filter);
    }

    Game::Filter filter = Game::FilterBuilder().Including<const TestHealth, const TestStruct>().Build();

    Game::Dataset set = world->Query(filter);

    for (int v = 0; v < set.numViews; v++)
    {
        Game::Dataset::View const& view = set.views[v];
        TestHealth* healths = (TestHealth*)view.buffers[0];
        TestStruct* strs = (TestStruct*)view.buffers[1];

        for (IndexT i = 0; i < view.numInstances; ++i)
        {
            TestHealth& h = healths[i];
            TestStruct& s = strs[i];

            VERIFY(s.foo == h.value);
        }
    }

    VERIFY(set.numViews > 3);

    Test::TestHealth* healths = (Test::TestHealth*)set.views[0].buffers[0];
    Test::TestStruct* structs = (Test::TestStruct*)set.views[0].buffers[1];

    // add a component to an entity that does not already have it. This should
    // move the entity from one table to another, and in this case
    // creating a new table that contains only one instance (this one)
    world->AddComponent<TestVec4>(entities[1]);

    Game::DestroyFilter(filter);
    Game::ReleaseDatasets();

    StepFrame();

    {
        Entity entity = CreatePlayerEntity(world);

        Game::Position pos = world->GetComponent<Game::Position>(entity);
        Game::Orientation orient = world->GetComponent<Game::Orientation>(entity);
        Game::Scale scale = world->GetComponent<Game::Scale>(entity);
        
        Game::Position pos2 = pos + vec3(1, 1, 1);
        Game::Orientation orient2 = orient * quat(2, 2, 2, 2);
        Game::Scale scale2 = scale + vec3(1, 1, 1);

        world->SetComponent(entity, pos2);
        world->SetComponent(entity, orient2);
        world->SetComponent(entity, scale2);

        // Verify that set and get is actually working
        VERIFY(world->GetComponent<Game::Position>(entity) != pos);
        VERIFY(world->GetComponent<Game::Position>(entity) == pos2);

        VERIFY(world->GetComponent<Game::Orientation>(entity) != orient);
        VERIFY(world->GetComponent<Game::Orientation>(entity) == orient2);

        VERIFY(world->GetComponent<Game::Scale>(entity) != scale);
        VERIFY(world->GetComponent<Game::Scale>(entity) == scale2);

        world->AddComponent<TestResource>(entity);
        
        StepFrame();

        TestResource testResource = world->GetComponent<TestResource>(entity);
        TestResource testResource2;
        testResource2.resource = "fjidklshjfkdshjkfds"_atm;
        world->SetComponent<TestResource>(entity, testResource2);

        VERIFY(world->GetComponent<TestResource>(entity).resource != testResource.resource);
        VERIFY(world->GetComponent<TestResource>(entity).resource == testResource2.resource);
    }

    {
        Entity entity = CreatePlayerEntity(world);

        // create a temporary component.
        // these are constructed directly if it has an OnStage delegate.
        // This queues the component in a cmd buffer. all add commands should be sorted before execution, based on which entities they belong to.
        // This way, we can move the entity once, even if it gets multiple components added in a single frame.
        Test::componentInit = Test::ComponentInitRecord();

        DecayTestComponent* testDecay = world->AddComponent<DecayTestComponent>(entity);

        TestResource* testResource = world->AddComponent<TestResource>(entity);
        // test that the OnInit function is actually executed correctly
        VERIFY(testResource->resource == "gnyrf.res"_atm);

        // The entity has no instance yet, so TestHealth is only on its chain of staged commands. That is what
        // the Init of TestResource read it from
        VERIFY(Test::componentInit.calls == 1);
        VERIFY(Test::componentInit.sawBatchComponent);

        testResource->resource = "foobar.res"_atm;

        // The components are staged rather than in a table, and the chain is what answers for them until the
        // queue runs
        VERIFY(world->HasComponent<TestResource>(entity));
        VERIFY(world->HasComponent<DecayTestComponent>(entity));
        VERIFY(world->GetComponent<TestResource>(entity).resource == "foobar.res"_atm);

        StepFrame();
        // The memory of testResource has been freed by the World, thus it's unsafe to use now.
        testResource = nullptr;
        testDecay = nullptr;

        // the components should be added now
        VERIFY(world->HasComponent<TestResource>(entity));
        VERIFY(world->HasComponent<DecayTestComponent>(entity));

        VERIFY(world->GetComponent<TestResource>(entity).resource == "foobar.res"_atm);
    }
    {
        Game::EntityTableCreateInfo tableInfo;
        tableInfo.name = "RawAllocationTest";
        tableInfo.components = Util::FixedArray<Game::ComponentId>(5);
        tableInfo.components[0] = Game::GetComponentId<Game::Entity>();
        tableInfo.components[1] = Game::GetComponentId<Game::Position>();
        tableInfo.components[2] = Game::GetComponentId<Game::Orientation>();
        tableInfo.components[3] = Game::GetComponentId<Game::Scale>();
        tableInfo.components[4] = Game::GetComponentId<TestVec4>();
        MemDb::TableId const table = world->CreateEntityTable(tableInfo);

        Entity const entity = world->AllocateEntityId();
        world->AllocateInstance(entity, table);
        VERIFY(world->GetComponent<TestVec4>(entity).v4 == Math::vec4(1, 2, 3, 4));
        world->InitializeInstance(entity);
        VERIFY(world->GetComponent<TestVec4>(entity).v4 == Math::vec4(123, 123, 123, 123));

        Entity const prefetchedEntity = world->AllocateEntityId();
        MemDb::RowId const prefetchedInstance = world->AllocateInstance(prefetchedEntity, table);
        VERIFY(world->GetComponent<TestVec4>(prefetchedEntity).v4 == Math::vec4(1, 2, 3, 4));
        world->InitializeInstance(prefetchedEntity, table, prefetchedInstance);
        VERIFY(world->GetComponent<TestVec4>(prefetchedEntity).v4 == Math::vec4(123, 123, 123, 123));
    }

    static bool hasExecutedUpdateFunc = false;
    std::function updateFunc = [&](World* world, Test::TestHealth const& testHealth, Test::TestStruct& testStruct)
    {
        hasExecutedUpdateFunc = true;
    };

    std::function updateFuncAsync = [](World* world, Test::TestHealth const& testHealth, Test::TestStruct& testStruct, Test::TestAsyncComponent)
    {
        testStruct.enumerable = Test::TestEnumType::Two;
        for (int i = 0; i < 100; i++)
        {
            testStruct.bar = Math::sqrt(10 + testStruct.bar);
        }
    };

    Game::ProcessorBuilder(world, "TestUpdateFunc").Func(updateFunc).Including<TestVec4>().Build();
    
    StepFrame();

    // make sure update func is actually executed
    VERIFY(hasExecutedUpdateFunc);

    // Test async processors
    for (int i = 0; i < 10000; i++)
    {
        CreateAsyncTestEntity(world);
    }

    StepFrame();
    
    Game::ProcessorBuilder(world, "TestUpdateFuncAsync").Func(updateFuncAsync).Async().Build();
    
    StepFrame();

    // Packed scenes can be instantiated repeatedly, are shared when preloaded twice, and unload
    // themselves when the last reference goes. A registered scene extension goes through export
    // and instantiation with capture, refContext and apply, the same way the scene files do.
    static bool testExtensionRegistered = false;
    if (!testExtensionRegistered)
    {
        Game::SceneExtension testExtension;
        testExtension.name = Util::StringAtom("TestExtension");
        testExtension.capture = &TestExtensionCapture;
        testExtension.refContext = &TestExtensionRefContext;
        testExtension.apply = &TestExtensionApply;
        Game::SceneExtensionRegistry::Register(testExtension);
        testExtensionRegistered = true;
    }

    Util::String const packedScenePath = "temp:levels/entitysystemtest.nscn";
    Game::World sourceWorld(Game::WorldHash('LSRC'), 7);
    Game::Entity sourceEntity = sourceWorld.CreateEntity(true);
    TestHealth* sourceHealth = sourceWorld.AddComponent<TestHealth>(sourceEntity);
    sourceHealth->value = 123;
    TestVec4* sourceVector = sourceWorld.AddComponent<TestVec4>(sourceEntity);
    sourceVector->v4 = Math::vec4(1, 2, 3, 4);

    // a second entity that a component field and the extension text both reference
    Game::Entity sourceRefTarget = sourceWorld.CreateEntity(true);
    TestHealth* refTargetHealth = sourceWorld.AddComponent<TestHealth>(sourceRefTarget);
    refTargetHealth->value = 42;

    TestRefHolder* sourceHolder = sourceWorld.AddComponent<TestRefHolder>(sourceEntity);
    sourceHolder->target = sourceRefTarget;

    // an entity that never comes along in the file: a reference to it must come back as no entity
    Game::World outsideWorld(Game::WorldHash('LOUT'), 10);
    sourceHolder->outside = outsideWorld.AllocateEntityId();

    sourceWorld.ExecuteAddComponentCommands();

    // the extension text names the reference target by guid, and the export info tells the file
    // which guid belongs to which entity, so the guid can be resolved after instantiating
    Util::Guid const refTargetGuid = Util::Guid::FromString("b9e66fb8-55ab-5c1e-b02c-b16d50ebd824");
    testExtensionTexts.Clear();
    testExtensionTexts.Add(sourceEntity, Util::String("{\"target\":\"") + refTargetGuid.AsString() + "\"}");

    Game::SceneExportInfo exportInfo;
    exportInfo.guidToEntity.Add(refTargetGuid, sourceRefTarget);

    VERIFY(sourceWorld.ExportScene(packedScenePath, &exportInfo));

    Game::World destinationWorld(Game::WorldHash('LDST'), 8);

    // the two source entities live in different tables, so each instance's holder (the one
    // with TestRefHolder) and reference target (the one with health 42) are found, not indexed
    auto findInstanceRoles = [&](const Util::Array<Game::Entity>& instance, Game::World& world,
                                 Game::Entity& holder, Game::Entity& refTarget)
    {
        holder = Game::Entity::Invalid();
        refTarget = Game::Entity::Invalid();
        for (Game::Entity entity : instance)
        {
            if (world.HasComponent<TestRefHolder>(entity))
                holder = entity;
            else if (world.GetComponent<TestHealth>(entity).value == 42)
                refTarget = entity;
        }
    };

    Ptr<Game::PackedScene> packedScene = destinationWorld.PreloadScene(packedScenePath);
    VERIFY(packedScene.isvalid());
    if (packedScene.isvalid())
    {
        // preloading the same unchanged file shares the loaded scene rather than reading it again
        Ptr<Game::PackedScene> shared = destinationWorld.PreloadScene(packedScenePath);
        VERIFY((Game::PackedScene*)shared == (Game::PackedScene*)packedScene);

        testExtensionCalls.Clear();
        testExtensionWorld = &destinationWorld;

        Util::Array<Game::Entity> firstInstance = packedScene->Instantiate();
        Util::Array<Game::Entity> secondInstance = packedScene->Instantiate();
        VERIFY(firstInstance.Size() == 2);
        VERIFY(secondInstance.Size() == 2);

        Game::Entity firstHolder = Game::Entity::Invalid(), firstTarget = Game::Entity::Invalid();
        Game::Entity secondHolder = Game::Entity::Invalid(), secondTarget = Game::Entity::Invalid();
        findInstanceRoles(firstInstance, destinationWorld, firstHolder, firstTarget);
        findInstanceRoles(secondInstance, destinationWorld, secondHolder, secondTarget);
        VERIFY(firstHolder != Game::Entity::Invalid() && firstTarget != Game::Entity::Invalid());
        VERIFY(secondHolder != Game::Entity::Invalid() && secondTarget != Game::Entity::Invalid());

        VERIFY(destinationWorld.GetComponent<TestHealth>(firstHolder).value == 123);
        VERIFY(destinationWorld.GetComponent<TestHealth>(secondHolder).value == 123);
        VERIFY(destinationWorld.GetComponent<TestVec4>(firstHolder).v4 == Math::vec4(123, 123, 123, 123));
        VERIFY(destinationWorld.GetComponent<TestVec4>(secondHolder).v4 == Math::vec4(123, 123, 123, 123));

        // component entity references come back as entities within the same instance, and a
        // reference to an entity that wasn't in the file comes back as no entity
        VERIFY(destinationWorld.GetComponent<TestRefHolder>(firstHolder).target == firstTarget);
        VERIFY(destinationWorld.GetComponent<TestRefHolder>(secondHolder).target == secondTarget);
        VERIFY(destinationWorld.GetComponent<TestRefHolder>(firstHolder).outside == Game::Entity::Invalid());

        // the extension was applied once per instantiation, and its guid resolved to the target
        // of that same instance
        VERIFY(testExtensionCalls.Size() == 2);
        VERIFY(testExtensionCalls[0].entity == firstHolder);
        VERIFY(testExtensionCalls[0].resolvedTarget == firstTarget);
        VERIFY(testExtensionCalls[0].targetHealth == 42);
        VERIFY(testExtensionCalls[1].entity == secondHolder);
        VERIFY(testExtensionCalls[1].resolvedTarget == secondTarget);
        VERIFY(testExtensionCalls[1].targetHealth == 42);

        // a force release only takes the scene out of the lookup: references still held stay
        // usable, and their entities are untouched
        destinationWorld.UnloadScene(packedScene);
        VERIFY(!packedScene->Instantiate().IsEmpty());
        VERIFY(destinationWorld.IsValid(firstInstance[0]));
        VERIFY(destinationWorld.IsValid(secondInstance[0]));
        testExtensionWorld = nullptr;
    }

    Game::World stagingWorld(Game::WorldHash('LSTG'), 9);
    stagingWorld.componentInitializationEnabled = false;
    Ptr<Game::PackedScene> stagingScene = stagingWorld.PreloadScene(packedScenePath);
    VERIFY(stagingScene.isvalid());
    if (stagingScene.isvalid())
    {
        Util::Array<Game::Entity> stagingInstance = stagingScene->Instantiate();
        VERIFY(stagingInstance.Size() == 2);

        Game::Entity stagingHolder = Game::Entity::Invalid(), stagingTarget = Game::Entity::Invalid();
        findInstanceRoles(stagingInstance, stagingWorld, stagingHolder, stagingTarget);
        VERIFY(stagingWorld.GetComponent<TestVec4>(stagingHolder).v4 == Math::vec4(1, 2, 3, 4));
        VERIFY(stagingWorld.GetComponent<TestRefHolder>(stagingHolder).target == stagingTarget);

        stagingWorld.UnloadScene(stagingScene);
    }
    IO::DeleteFile(packedScenePath);

    // Compiled scenes spawn through the world: preload once, instantiate as many times as you
    // want, and the roots land where the spawn placed them. A reference that outlives its world
    // answers empty rather than crashing.
    {
        Game::World prefabSource(Game::WorldHash('LPSR'), 12);
        Game::Entity prefabRoot = prefabSource.CreateEntity(true);
        prefabSource.AddComponent<Game::Position>(prefabRoot);
        Game::Entity prefabChild = prefabSource.CreateEntity(true);
        Game::Position* childPos = prefabSource.AddComponent<Game::Position>(prefabChild);
        childPos->set(10, 0, 0);
        Game::HTransform* childTransform = prefabSource.AddComponent<Game::HTransform>(prefabChild);
        childTransform->parent = prefabRoot;
        prefabSource.ExecuteAddComponentCommands();

        Util::String const prefabPath = "temp:levels/entitysystemtest_prefab.nscn";
        VERIFY(prefabSource.ExportScene(prefabPath));

        Ptr<Game::PackedScene> survivor;
        {
            Game::World spawnWorld(Game::WorldHash('LSPW'), 13);
            entityCreatedNotifyCount = 0;
            spawnWorld.SetEntityCreatedCallback(Game::EntityCreatedCallback::FromFunction<&CountEntityCreated>());
            Ptr<Game::PackedScene> packed = spawnWorld.PreloadScene(prefabPath);
            VERIFY(packed.isvalid());
            if (packed.isvalid())
            {
                Util::Array<Game::Entity> firstSpawn = packed->Instantiate(Math::vec3(1, 2, 3), Math::quat(0, 0, 0, 1));
                VERIFY(firstSpawn.Size() == 2);
                if (firstSpawn.Size() == 2)
                {
                    // the roots come first, and the root of this scene is the entity with no
                    // transform link: it lands where the spawn placed it, not at the file's origin
                    VERIFY(!spawnWorld.HasComponent<Game::HTransform>(firstSpawn[0]));
                    VERIFY(spawnWorld.GetComponent<Game::Position>(firstSpawn[0]) == Math::vec3(1, 2, 3));

                    // the child reference survived the compile and points within this spawn
                    VERIFY(spawnWorld.GetComponent<Game::HTransform>(firstSpawn[1]).parent == firstSpawn[0]);

                    // instantiating again gives a second, separate set from the same loaded data
                    Util::Array<Game::Entity> secondSpawn =
                        packed->Instantiate(Math::vec3(0, 0, 0), Math::quat(0, 0, 0, 1));
                    VERIFY(secondSpawn.Size() == 2);
                    VERIFY(secondSpawn[0] != firstSpawn[0]);
                }
                VERIFY(entityCreatedNotifyCount == 4);
                spawnWorld.SetEntityCreatedCallback(Game::EntityCreatedCallback());

                // one reference is kept past the world: when the world goes, the scene it preloaded
                // stops being usable, but nothing is freed from under this reference and nothing
                // crashes
                survivor = packed;
            }
        }
        VERIFY(survivor.isvalid());
        VERIFY(survivor->Instantiate().IsEmpty());
        survivor = nullptr;

        IO::DeleteFile(prefabPath);
    }

    // The decay callback of a component runs both when the component is removed from a live entity
    // and when it goes away with its entity, and it runs while the component is still reachable,
    // which is what lets a manager release anything that hangs off the component
    {
        Test::componentDecay = Test::ComponentDecayRecord();

        Game::Entity keepEntity = CreateEnemyEntity(world);
        world->AddComponent<DecayTestComponent>(keepEntity);
        StepFrame();

        world->RemoveComponent<DecayTestComponent>(keepEntity);
        StepFrame();

        VERIFY(Test::componentDecay.calls == 1);
        VERIFY(Test::componentDecay.liveReads == 1);
        VERIFY(Test::componentDecay.lastEntity == keepEntity);

        Game::Entity goneEntity = CreateEnemyEntity(world);
        world->AddComponent<DecayTestComponent>(goneEntity);
        StepFrame();

        world->DeleteEntity(goneEntity);
        StepFrame();

        VERIFY(Test::componentDecay.calls == 2);
        VERIFY(Test::componentDecay.liveReads == 2);
        VERIFY(Test::componentDecay.lastEntity == goneEntity);

        world->DeleteEntity(keepEntity);
        StepFrame();
    }

    // A component which is only staged is not in a table, so a write has to go to the chain, which is what
    // answers for it. This is the state an entity is in between an add and the queue: HasComponent answers true
    // through the chain, and a write through the table asserts. What is written to the chain is what the queue
    // copies into the table. The write is not a modified write, because there is no row to mark, and the instance
    // the queue makes is not flagged
    {
        Game::World stagingWorld(Game::WorldHash('LWRT'), 10);
        stagingWorld.componentInitializationEnabled = false;

        Game::Entity stagedEntity = stagingWorld.CreateEntity();
        const Game::ComponentId healthId = Game::GetComponentId<TestHealth>();

        stagingWorld.AddComponent<TestHealth>(stagedEntity);
        VERIFY(stagingWorld.HasComponent(stagedEntity, healthId));

        TestHealth health;
        health.value = 42;
        stagingWorld.SetComponentValue(stagedEntity, healthId, &health, MemDb::AttributeRegistry::TypeSize(healthId));

        // The chain is the only place the component is before the queue runs
        VERIFY(stagingWorld.GetComponent<TestHealth>(stagedEntity).value == 42);

        stagingWorld.ExecuteAddComponentCommands();

        // The queue copies what the chain held into the table
        VERIFY(stagingWorld.HasComponent(stagedEntity, healthId));
        VERIFY(stagingWorld.GetComponent<TestHealth>(stagedEntity).value == 42);
    }

    t->StopTime();
}

} // namespace Test
