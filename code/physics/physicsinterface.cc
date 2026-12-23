//------------------------------------------------------------------------------
//  physicsinterface.cc
//  (C) 2019-2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "core/cvar.h"
#include "foundation/stdneb.h"
#include "PxConfig.h"
#include "PxPhysicsAPI.h"
#include "physicsinterface.h"
#include "physics/debugui.h"
#include "physics/utils.h"
#include "physics/actorcontext.h"
#include "math/scalar.h"
#include "timing/time.h"
#include "physics/physxstate.h"
#include "physics/streamactorpool.h"
#include "physics/formats/formats.h"
#include "resources/resourceserver.h"
#include "io/assignregistry.h"
#include "io/ioserver.h"
#include "nflatbuffer/flatbufferinterface.h"
#include "flat/physics/collisions.h"
#include "util/color.h"

#define PHYSX_MEMORY_ALLOCATION_DEBUG false
#define PHYSX_THREADS 4

using namespace physx;
using namespace Physics;

namespace
{
/// Physx simulation filter
PxFilterFlags Simulationfilter(PxFilterObjectAttributes attributes0,
                               PxFilterData                filterData0,
                               PxFilterObjectAttributes    attributes1,
                               PxFilterData                filterData1,
                               PxPairFlags& pairFlags,
                               const void* constantBlock,
                               PxU32                       constantBlockSize)
{
    PxFilterFlags filterFlags = PxDefaultSimulationFilterShader(attributes0, filterData0, attributes1, filterData1, pairFlags, constantBlock, constantBlockSize);

    if (PxFilterObjectIsTrigger(attributes0) || PxFilterObjectIsTrigger(attributes1))
    {
        const PxFilterData& volume = PxFilterObjectIsTrigger(attributes0) ? filterData0 : filterData1;
        const PxFilterData& other = PxFilterObjectIsTrigger(attributes0) ? filterData1 : filterData0;

        if (other.word0 != 0 && (volume.word2 & other.word0) == 0)
            return PxFilterFlag::eSUPPRESS;

        if (!(volume.word3 & 1))
            pairFlags &= ~PxPairFlag::eNOTIFY_TOUCH_LOST;

        return filterFlags;
    }

    if (pairFlags & PxPairFlag::eSOLVE_CONTACT)
    {
        if (filterData0.word1 & CollisionFeedback_Full || filterData1.word1 & CollisionFeedback_Full)
        {
            pairFlags |= PxPairFlag::eNOTIFY_TOUCH_FOUND | PxPairFlag::eNOTIFY_TOUCH_PERSISTS | PxPairFlag::eNOTIFY_TOUCH_LOST | PxPairFlag::eDETECT_DISCRETE_CONTACT | PxPairFlag::eNOTIFY_CONTACT_POINTS;
        }
        else if (filterData0.word1 & CollisionFeedback_Single || filterData1.word1 & CollisionFeedback_Single)
        {
            pairFlags |= PxPairFlag::eNOTIFY_TOUCH_FOUND | PxPairFlag::eDETECT_DISCRETE_CONTACT | PxPairFlag::eNOTIFY_CONTACT_POINTS;
        }
    }
    return filterFlags;
}
};

namespace Physics
{

void LoadMaterialTable(const IO::URI& materialTable);
Ptr<Physics::StreamActorPool> actorLoader;
//------------------------------------------------------------------------------
/**
*/
void
Setup()
{
    Physics::RegisterDefaultGeometryLoader();
    state.Setup();
    actorLoader = Physics::StreamActorPool::Create(); actorLoader->Setup();

    // actors are addressed with URNs in the phys namespace, folder:file:phys, which resolves to phys:folder/file.actor.
    // Like the graphics loaders the loader is also registered by its file extension, which resource reloads look it up by
    Resources::ResourceServer::Instance()->RegisterStreamLoader("phys", actorLoader);
    Resources::ResourceServer::Instance()->RegisterStreamLoader("actor", actorLoader);
    IO::Path::AddExportMapping("phys", "actor");
    IO::AssignRegistry::Instance()->SetAssign(IO::Assign("phys","export:physics"));

    Physics::actorPool = Resources::GetStreamLoader<Physics::StreamActorPool>();

    // fallback material
    state.FallbackMaterial.material = state.physics->createMaterial(0.7f, 0.7f, 0.3f);
    state.FallbackMaterial.density = 1.0f;
    state.FallbackMaterial.name = Util::StringAtom("_fallback");
    state.FallbackMaterial.serialId = state.FallbackMaterial.name.StringHashCode();

    LoadMaterialTable("sysphys:physicsmaterials.pmat");
    LoadMaterialTable("phys:physicsmaterials.pmat");

    //FIXME this should be somewhere in a toolkit component instead
    Flat::FlatbufferInterface::Init();    
}

//------------------------------------------------------------------------------
/**
*/
void ShutDown()
{
    state.Shutdown();
}

//------------------------------------------------------------------------------
/**
*/
IndexT
CreateScene()
{
    n_assert(state.foundation);
    IndexT idx = -1;
    if (!state.deadSceneIds.IsEmpty())
    {
        idx = state.deadSceneIds.Back();
        state.deadSceneIds.EraseBack();
    }
    else
    {
        idx = state.activeScenes.Size();
    }
    state.activeSceneIds.Append(idx);

    if (idx < state.activeScenes.Size())
        state.activeScenes[idx] = Scene();
    else
        state.activeScenes.Append(Scene());

    Scene & scene = state.activeScenes[idx];
    //scene.dispatcher = PxDefaultCpuDispatcherCreate(PHYSX_THREADS);
    scene.dispatcher = PxDefaultCpuDispatcherCreate(0);

    PxSceneDesc sceneDesc(state.physics->getTolerancesScale());
    sceneDesc.gravity = PxVec3(0.0f, -9.81f, 0.0f);
    sceneDesc.cpuDispatcher = scene.dispatcher;
    sceneDesc.filterShader = Simulationfilter;
    sceneDesc.flags.raise(PxSceneFlag::eENABLE_ACTIVE_ACTORS);
	// we probably want to make this configurable, lets enable it for now
    sceneDesc.staticKineFilteringMode = PxPairFilteringMode::eKEEP;
    
    // Resolving contacts between two kinematic objects is invalid. Just kill for now
    sceneDesc.kineKineFilteringMode = PxPairFilteringMode::eKILL;

    sceneDesc.userData = (void*)(uintptr_t)idx;
    scene.scene = state.physics->createScene(sceneDesc);
    scene.scene->setSimulationEventCallback(&state);
    scene.controllerManager= PxCreateControllerManager(*scene.scene);
    scene.controllerManager->setTessellation(true, 0.5f);

#ifdef NEBULA_DEBUG
    scene.scene->getScenePvdClient()->setScenePvdFlags(PxPvdSceneFlag::eTRANSMIT_CONSTRAINTS | PxPvdSceneFlag::eTRANSMIT_CONTACTS | PxPvdSceneFlag::eTRANSMIT_SCENEQUERIES );
#endif
    scene.physics = state.physics;
    scene.foundation = state.foundation;
    scene.eventBuffer.Reserve(256);
    scene.triggerEventBuffer.Reserve(256);
    scene.jointBreakBuffer.Reserve(16);
    return idx;
}

//------------------------------------------------------------------------------
/**
*/
void
DestroyScene(IndexT sceneId)
{
    n_assert(state.foundation);
    n_assert(sceneId < state.activeScenes.Size());
    IndexT activeIndex = state.activeSceneIds.FindIndex(sceneId);
    n_assert(activeIndex != InvalidIndex);

    Scene& scene = state.activeScenes[sceneId];

    // The controller manager goes first, because a controller owns the actor it is in the scene with, and
    // releasing a controller reads the shapes off that actor. Releasing the actors first leaves the
    // manager pointing at an actor that is already gone
    scene.controllerManager->release();

    auto actorCount = scene.scene->getNbActors(PxActorTypeFlag::eRIGID_STATIC | PxActorTypeFlag::eRIGID_DYNAMIC);
    if (actorCount > 0)
    {
        n_warn("Destroying non-empty physics scene");
        PxU32 bufferSize = actorCount * sizeof(PxActor*);
        PxActor** actorBuffer = (PxActor**)Memory::Alloc(Memory::PhysicsHeap, bufferSize);
        scene.scene->getActors(PxActorTypeFlag::eRIGID_STATIC | PxActorTypeFlag::eRIGID_DYNAMIC, actorBuffer, bufferSize);
        for (int i = 0; i < actorCount; i++)
        {
            actorBuffer[i]->release();
        }
        Memory::Free(Memory::PhysicsHeap, actorBuffer);
    }

    scene.scene->release();
    scene.dispatcher->release();

    scene.foundation = nullptr;
    scene.physics = nullptr;
    scene.scene = nullptr;
    scene.controllerManager = nullptr;
    scene.dispatcher = nullptr;
    scene.updateFunction = nullptr;
    scene.updateFunction = nullptr;
    scene.eventCallback = nullptr;
    scene.triggerEventCallback = nullptr;
    scene.jointBreakCallback = nullptr;
    scene.eventBuffer.Clear();
    scene.triggerEventBuffer.Clear();
    scene.jointBreakBuffer.Clear();
    scene.activeActors.Clear();

    state.deadSceneIds.Append(sceneId);
    state.activeSceneIds.EraseIndex(activeIndex);
}

//------------------------------------------------------------------------------
/**
*/
Physics::Scene &
GetScene(IndexT idx)
{
    n_assert(idx < state.activeScenes.Size() && state.activeSceneIds.FindIndex(idx) != InvalidIndex);
    return state.activeScenes[idx];
}

//------------------------------------------------------------------------------
/**
*/
void
SetEventCallback(EventCallbackType callback, IndexT sceneId)
{
    Scene &scene = GetScene(sceneId);
    scene.eventCallback = callback;
}

//------------------------------------------------------------------------------
/**
*/
void
SetTriggerEventCallback(TriggerEventCallbackType callback, IndexT sceneId)
{
    Scene& scene = GetScene(sceneId);
    scene.triggerEventCallback = callback;
}

//------------------------------------------------------------------------------
/**
*/
void
SetJointBreakCallback(JointBreakCallbackType callback, IndexT sceneId)
{
    Scene& scene = GetScene(sceneId);
    scene.jointBreakCallback = callback;
}

//------------------------------------------------------------------------------
/**
*/
void
SetActiveActorCallback(UpdateFunctionType callback, IndexT sceneId)
{
    Scene& scene = GetScene(sceneId);
    scene.updateFunction = callback;
}

//------------------------------------------------------------------------------
/**
*/
void
RenderDebug()
{
    DrawPhysicsDebug(); 
}


//------------------------------------------------------------------------------
/**
*/
void
LoadCollisionFilters()
{
    const IO::URI collisionTable("phys:CollisionFilters.filt");
    Util::String collisionsString;

    if (IO::ReadFile(collisionTable, collisionsString))
    {
        Physics::FilterBehavioursT behaviours;
        Flat::FlatbufferInterface::DeserializeFlatbuffer<Physics::FilterBehaviours>(behaviours, (uint8_t*)collisionsString.AsCharPtr());
        for (auto const& respone : behaviours.responses)
        {

        }
    }
}

//------------------------------------------------------------------------------
/**
*/
void
LoadMaterialTable(const IO::URI & materialTable)
{
    const IO::URI materialtable(materialTable);
    Util::String materialsString;

    if (IO::ReadFile(materialtable, materialsString))
    {
        Physics::MaterialsT materials;
        Flat::FlatbufferInterface::DeserializeFlatbuffer<Physics::Materials>(materials, (uint8_t*)materialsString.AsCharPtr());
        for (auto const& material : materials.entries)
        {
            SetPhysicsMaterial(material->name, material->static_friction, material->dynamic_friction, material->restitution, material->density, material->friction_combine, material->restition_combine, material->damping_combine);
        }
    }
}

//------------------------------------------------------------------------------
/**
*/
Physics::Material&
GetMaterial(IndexT idx)
{
    if (state.materials.IsValidIndex(idx))
    {
        return state.materials[idx];
    }
    return state.FallbackMaterial;
}

//------------------------------------------------------------------------------
/**
*/
void
SetOnSleepCallback(Util::Delegate<void(ActorId* id, SizeT num)> const& callback)
{
    state.onSleepCallback = callback;
}

//------------------------------------------------------------------------------
/**
*/
void
SetOnWakeCallback(Util::Delegate<void(ActorId* id, SizeT num)> const& callback)
{
    state.onWakeCallback = callback;
}

//------------------------------------------------------------------------------
/**
*/
IndexT
SetPhysicsMaterial(Util::StringAtom name, float staticFriction, float dynamicFriction, float restitution, float density, Physics::CombineMode frictionCombineMode, Physics::CombineMode restitutionCombineMode, Physics::CombineMode dampingCombineMode)
{
    static const auto convertCombine = [](Physics::CombineMode mode)
    {
        switch (mode)
        {
            case CombineMode_Average : return PxCombineMode::eAVERAGE;
            case CombineMode_Min : return PxCombineMode::eMIN;
            case CombineMode_Max : return PxCombineMode::eMAX;
            case CombineMode_Multiply : return PxCombineMode::eMULTIPLY;
            default: n_error("unknown PxCombineMode");
        }
        return PxCombineMode::eAVERAGE;
    };
    n_assert(state.physics);
    if (state.materialNameTable.Contains(name))
    {
        IndexT idx = state.materialNameTable[name];
        Material& mat = state.materials[idx];
        mat.density = density;
        mat.material->setDynamicFriction(dynamicFriction);
        mat.material->setStaticFriction(staticFriction);
        mat.material->setRestitution(restitution);
        mat.material->setFrictionCombineMode(convertCombine(frictionCombineMode));
        mat.material->setRestitutionCombineMode(convertCombine(restitutionCombineMode));
        mat.material->setDampingCombineMode(convertCombine(dampingCombineMode));
        return idx;
    }
    else
    {
        PxMaterial* newMat = state.physics->createMaterial(staticFriction, dynamicFriction, restitution);
        newMat->setFrictionCombineMode(convertCombine(frictionCombineMode));
        newMat->setRestitutionCombineMode(convertCombine(restitutionCombineMode));
        newMat->setDampingCombineMode(convertCombine(dampingCombineMode));
        state.materials.Append(Material());
        IndexT newIdx = state.materials.Size() - 1;
        Material& mat = state.materials[newIdx];
        mat.material = newMat;
        mat.density = density;
        mat.name = name;
        mat.serialId = name.StringHashCode();
        state.materialNameTable.Add(name, newIdx);
        return newIdx;
    }
}

//------------------------------------------------------------------------------
/**
*/
IndexT
LookupMaterial(Util::StringAtom name)
{
    // the table is sorted by name, so the slot of a name is not the index of its material
    IndexT slot = InvalidIndex;
    if (!state.materialNameTable.Contains(name, slot))
    {
        return InvalidIndex;
    }
    return state.materialNameTable.ValueAtIndex(slot);
}

//------------------------------------------------------------------------------
/**
*/
SizeT
GetNrMaterials()
{
    return state.materials.Size();
}


//------------------------------------------------------------------------------
/**
*/
void
Step(Timing::Time delta)
{
    state.Step(delta);
}

//------------------------------------------------------------------------------
/**
*/
void
Step(Timing::Time delta, IndexT scene)
{
    state.Step(delta, scene);
}

//------------------------------------------------------------------------------
/**
*/
void
FlushOmniPvd()
{
    state.FlushOmniPvd();
}

//------------------------------------------------------------------------------
/**
*/
ActorId
CreateActorInstance(Physics::ActorResourceId id, Math::transform const & trans, Physics::ActorType type, uint64_t userData, IndexT scene)
{
    return Physics::actorPool->CreateActorInstance(id, trans, type, userData, scene);
}

//------------------------------------------------------------------------------
/**
*/
void
DestroyActorInstance(Physics::ActorId id)
{
    Physics::actorPool->DiscardActorInstance(id);
}

}
