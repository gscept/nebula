//------------------------------------------------------------------------------
//  physicsfeature/physicsfeatureunit.cc
//  (C) 2019-2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "application/stdneb.h"
#include "physicsfeature/physicsfeatureunit.h"
#include "physics/debugui.h"
#include "physicsinterface.h"
#include "basegamefeature/managers/timemanager.h"
#include "physicsfeature/managers/physicsmanager.h"
#include "physics/actorcontext.h"
#include "game/api.h"
#include "game/world.h"
#include "components/physicsfeature.h"
#include "managers/charactermanager.h"
#if WITH_NEBULA_EDITOR
#include "physicsfeature/editor/physicseditor.h"
#include "physicsfeature/editor/physicsgizmo.h"
#endif

namespace PhysicsFeature
{
__ImplementClass(PhysicsFeature::PhysicsFeatureUnit, 'PXFU' , Game::FeatureUnit);
__ImplementSingleton(PhysicsFeatureUnit);

//------------------------------------------------------------------------------
/**
*/
PhysicsFeatureUnit::PhysicsFeatureUnit()
{
    __ConstructSingleton;
}

//------------------------------------------------------------------------------
/**
*/
PhysicsFeatureUnit::~PhysicsFeatureUnit()
{
    __DestructSingleton;
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsFeatureUnit::OnAttach()
{
    // the PhysicsActor component is the handle which owns the physx actor of an entity. The body and
    // collider components ensure a handle on init and release their actor and shapes on decay,
    // everything in between setup and teardown is a change, and changes are pinged by whoever made them
    this->RegisterComponentType<PhysicsActor>({ .decay = true, .runtime = true, .OnInit = &PhysicsManager::InitPhysicsActor });
    this->RegisterComponentType<IsKinematic>();
    this->RegisterComponentType<Character>({ .decay = true, .runtime = true, .OnInit = &PhysicsManager::InitCharacter, .OnDecay = &PhysicsManager::OnCharacterDecay });

    this->RegisterComponentType<PhysicsResource>({ .OnInit = &PhysicsManager::InitPhysicsResource, .OnDecay = &PhysicsManager::OnBodyComponentDecay<PhysicsFeature::PhysicsResource> });
    this->RegisterComponentType<Rigidbody>({ .OnInit = &PhysicsManager::InitRigidbody, .OnDecay = &PhysicsManager::OnBodyComponentDecay<PhysicsFeature::Rigidbody> });
    this->RegisterComponentType<StaticBody>({ .OnInit = &PhysicsManager::InitStaticBody, .OnDecay = &PhysicsManager::OnBodyComponentDecay<PhysicsFeature::StaticBody> });
    // read on every physics step and never built into the actor, so it needs no init and no change marks
    this->RegisterComponentType<ConstantForce>();
    this->RegisterComponentType<BoxCollider>({ .OnInit = &PhysicsManager::InitBoxCollider, .OnDecay = &PhysicsManager::OnColliderComponentDecay<PhysicsFeature::BoxCollider> });
    this->RegisterComponentType<SphereCollider>({ .OnInit = &PhysicsManager::InitSphereCollider, .OnDecay = &PhysicsManager::OnColliderComponentDecay<PhysicsFeature::SphereCollider> });
    this->RegisterComponentType<CapsuleCollider>({ .OnInit = &PhysicsManager::InitCapsuleCollider, .OnDecay = &PhysicsManager::OnColliderComponentDecay<PhysicsFeature::CapsuleCollider> });
    this->RegisterComponentType<PlaneCollider>({ .OnInit = &PhysicsManager::InitPlaneCollider, .OnDecay = &PhysicsManager::OnColliderComponentDecay<PhysicsFeature::PlaneCollider> });
    this->RegisterComponentType<MeshCollider>({ .OnInit = &PhysicsManager::InitMeshCollider, .OnDecay = &PhysicsManager::OnColliderComponentDecay<PhysicsFeature::MeshCollider> });
    this->RegisterComponentType<HeightFieldCollider>({ .OnInit = &PhysicsManager::InitHeightFieldCollider, .OnDecay = &PhysicsManager::OnColliderComponentDecay<PhysicsFeature::HeightFieldCollider> });
    this->RegisterComponentType<TriggerVolume>({ .decay = true, .OnInit = &PhysicsManager::InitTriggerVolume, .OnDecay = &PhysicsManager::OnTriggerVolumeDecay });

    // A joint is built on the body of its entity and on the body it is connected to, once both have their actors
    this->RegisterComponentType<FixedJoint>({ .OnInit = &PhysicsManager::InitJointComponent<FixedJoint>, .OnDecay = &PhysicsManager::OnJointComponentDecay<FixedJoint> });
    this->RegisterComponentType<DistanceJoint>({ .OnInit = &PhysicsManager::InitJointComponent<DistanceJoint>, .OnDecay = &PhysicsManager::OnJointComponentDecay<DistanceJoint> });
    this->RegisterComponentType<HingeJoint>({ .OnInit = &PhysicsManager::InitJointComponent<HingeJoint>, .OnDecay = &PhysicsManager::OnJointComponentDecay<HingeJoint> });
    this->RegisterComponentType<D6Joint>({ .OnInit = &PhysicsManager::InitJointComponent<D6Joint>, .OnDecay = &PhysicsManager::OnJointComponentDecay<D6Joint> });

#if WITH_NEBULA_EDITOR
    // The feature's own contribution. It is registered at attach, because the editor reads the
    // registry at open
    RegisterEditorContributions();

    // The components have to be registered before their ids exist, which is what the lines above do
    RegisterColliderGizmos();
#endif
}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsFeatureUnit::OnActivate()
{
    FeatureUnit::OnActivate();

    this->cl_debug_draw_physics = Core::CVarGet("cl_debug_draw_physics");

    Game::World* world = Game::GetWorld(WORLD_DEFAULT);

    Game::TimeSourceCreateInfo timeSourceInfo;
    timeSourceInfo.hash = TIMESOURCE_PHYSICS;
    timeSourceInfo.fixedFrameTime = PHYSICS_RATE;
    Game::Time::CreateTimeSource(timeSourceInfo);

    // The physics frame is a fixed event, which runs once for every step the physics time source has available.
    // Everything which reads or writes the actors has to be inside the event, because PhysX only allows that
    // before simulate() and after fetchResults(). The event sits between OnFrame and OnEndFrame, so the gameplay
    // processors of the frame write the poses the step uses. It has to be registered before the managers build
    // their processors on it
    Game::FrameEventCreateInfo eventInfo;
    eventInfo.order = 150;
    eventInfo.name = "OnPhysicsFrame"_atm;
    eventInfo.fixedStep = PHYSICS_RATE;
    eventInfo.timeSourceHash = TIMESOURCE_PHYSICS;
    this->physicsEvent = world->GetFramePipeline().RegisterFrameEvent(eventInfo);

    // The step only runs for a world which is simulating, which is what keeps a world in editor mode from
    // simulating while the ones running gameplay do
    this->physicsEvent->AddCallback(150, Game::PlayPhase, [this](Game::World* world)
    {
        Physics::Step(Game::Time::GetTimeSource(TIMESOURCE_PHYSICS)->frameTime, this->SceneForWorld(world));
    });

    Physics::Setup();

    IndexT defaultScene = Physics::CreateScene();
    this->physicsWorlds.Add(world, defaultScene);

    this->AttachManager(PhysicsManager::Create());
    this->AttachManager(CharacterManager::Create());

    Physics::SetOnSleepCallback([](Physics::ActorId* actors, SizeT num)
    {
        // FIXME: This assumes all actors are in the default world.
        //        This might not be true and we should allow multiple physics stages as well.
        Game::World* world = Game::GetWorld(WORLD_DEFAULT);
        Game::ComponentId staticPid = Game::GetComponentId("Game.Static"_atm);
        for (IndexT i = 0; i < num; i++)
        {
            n_assert(Physics::ActorContext::IsValid(actors[i]));
            Physics::Actor& actor = Physics::ActorContext::GetActor(actors[i]);
            Game::Entity entity = Game::Entity::FromId((Ids::Id32)actor.userData);
            n_assert(world->IsValid(entity) && world->HasInstance(entity));
            world->AddComponent<Game::Static>(entity);
        }
    });
    Physics::SetOnWakeCallback([](Physics::ActorId* actors, SizeT num)
    {
        // FIXME: This assumes all actors are in the default world.
        //        This might not be true and we should allow multiple physics stages as well.
        Game::World* world = Game::GetWorld(WORLD_DEFAULT);
        Game::ComponentId staticPid = Game::GetComponentId<Game::Static>();
        for (IndexT i = 0; i < num; i++)
        {
            n_assert(Physics::ActorContext::IsValid(actors[i]));
            Physics::Actor& actor = Physics::ActorContext::GetActor(actors[i]);
            Game::Entity entity = Game::Entity::FromId((Ids::Id32)actor.userData);
            n_assert(world->IsValid(entity) && world->HasInstance(entity));

            if (world->HasComponent(entity, staticPid))
                world->RemoveComponent(entity, staticPid);
        }
    });
    Physics::SetEventCallback([](const Util::Array<Physics::ContactEvent>& buffer)
    {
        Game::World* world = Game::GetWorld(WORLD_DEFAULT);
        for (auto const& contact : buffer)
        {
            if (Physics::ActorContext::IsValid(contact.actor0))
            {
                Physics::Actor& actor = Physics::ActorContext::GetActor(contact.actor0);
                Game::Entity entity = Game::Entity::FromId((Ids::Id32)actor.userData);
                if (world->IsValid(entity))
                {
                    PhysicsFeature::ContactEventMessage::Send(entity, contact);
                }
            }
            if (Physics::ActorContext::IsValid(contact.actor1))
            {
                Physics::Actor& actor = Physics::ActorContext::GetActor(contact.actor1);
                Game::Entity entity = Game::Entity::FromId((Ids::Id32)actor.userData);
                if (world->IsValid(entity))
                {
                    PhysicsFeature::ContactEventMessage::Send(entity, contact);
                }
            }            
        }
    });

    Physics::SetTriggerEventCallback([](const Util::Array<Physics::TriggerEvent>& buffer)
    {
        Game::World* world = Game::GetWorld(WORLD_DEFAULT);
        for (auto const& event : buffer)
        {
            Game::Entity entity = Game::Entity::FromId((Ids::Id64)event.entity);
            if (world->IsValid(entity))
            {
                PhysicsFeature::TriggerEventMessage::Send(entity, event);
            }
        }
    });

    Physics::SetJointBreakCallback(&PhysicsManager::OnJointBreak);

}

//------------------------------------------------------------------------------
/**
*/
void
PhysicsFeatureUnit::OnDeactivate()
{   
    FeatureUnit::OnDeactivate();

#if WITH_NEBULA_EDITOR
    // Taken back here rather than by the editor, because the editor never knew who registered them
    ClearColliderGizmos();
#endif

    for (auto const& scene : this->physicsWorlds)
    {
        Physics::DestroyScene(scene.Value());
    }
    Physics::ShutDown();
}


//------------------------------------------------------------------------------
/**
*/
void
PhysicsFeatureUnit::OnBeforeCleanup(Game::World* world)
{
    if (this->physicsWorlds.Contains(world))
    {
        IndexT scene = this->physicsWorlds[world];

        // this is where managers destroy their actors, which has to happen before the scene goes away
        FeatureUnit::OnBeforeCleanup(world);

        // destroy the scene with the world
        Physics::DestroyScene(scene);
        this->physicsWorlds.Erase(world);
    }
}

//------------------------------------------------------------------------------
/**
*/
IndexT
PhysicsFeatureUnit::SceneForWorld(Game::World* world)
{
    if (!this->physicsWorlds.Contains(world))
    {
        this->physicsWorlds.Add(world, Physics::CreateScene());
    }
    return this->physicsWorlds[world];
}

//------------------------------------------------------------------------------
/**
    Objects created outside a simulation step (levels loaded in the editor,
    which never steps) would otherwise wait in the OmniPVD send buffer.
*/
void
PhysicsFeatureUnit::OnEndFrame()
{
    FeatureUnit::OnEndFrame();
    Physics::FlushOmniPvd();
}

//------------------------------------------------------------------------------
/**
*/
void 
PhysicsFeatureUnit::OnRenderDebug()
{
    int drawPhysics = Core::CVarReadInt(this->cl_debug_draw_physics);
    if (this->debugDrawPhysicsLastValue != drawPhysics)
    {
        Physics::EnableDebugDrawing(drawPhysics);
    }

    this->debugDrawPhysicsLastValue = drawPhysics;

    if (!drawPhysics)
        return;

    Physics::RenderDebug();
}

} // namespace PhysicsFeature
