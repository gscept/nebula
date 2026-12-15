#pragma once
//------------------------------------------------------------------------------
/**
    Private PhysX state object

    @copyright
    (C) 2019-2020 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------

#include "physicsinterface.h"
#include "physics/callbacks.h"
#include "ids/idgenerationpool.h"
#include "util/set.h"
#include "system/library.h"

#define MAX_SHAPE_OVERLAPS 256

namespace physx
{
class PxOmniPvd;
}
class OmniPvdSocketStream;

namespace Physics
{

class PhysxState : public physx::PxSimulationEventCallback
{
public:
    physx::PxFoundation * foundation;
    physx::PxPhysics * physics;
    physx::PxPvd *pvd;
    physx::PxPvdTransport *transport;
    /// OmniPVD streaming to opvd-viewer, when one was listening at startup
    physx::PxOmniPvd* omniPvd;
    OmniPvdSocketStream* omniPvdStream;
    System::Library omniPvdRuntime;
    Util::Delegate<void(ActorId*, SizeT)> onSleepCallback;
    Util::Delegate<void(ActorId*, SizeT)> onWakeCallback;
    Physics::Allocator allocator;
    Physics::ErrorCallback errorCallback;
    Physics::Material FallbackMaterial;
    Util::Set<Ids::Id32> awakeActors;

    Util::Dictionary<Util::StringAtom, IndexT> materialNameTable;

    Util::StackArray<Physics::Scene, 8> activeScenes;
    Util::StackArray<Physics::Material, 16> materials;
    
    Util::StackArray<IndexT, 8> activeSceneIds;
    Util::StackArray<IndexT, 8> deadSceneIds;
    /// the scene whose fetchResults is running, PhysX calls the simulation event callbacks from there
    IndexT fetchingScene;

    physx::PxOverlapHit overlapBuffer[MAX_SHAPE_OVERLAPS];

    /// 
    PhysxState();
    /// Setup Px subsystems
    void Setup();
    ///
    void Shutdown();

    /// convenience function to do a sync simulation step on every scene
    void Step(Timing::Time delta);
    /// one sync simulation step of a single scene. Actor reads and writes have to happen outside of this
    void Step(Timing::Time delta, IndexT scene);

    /// create new empty actor
    physx::PxRigidActor* CreateActor(ActorType type, Math::mat4 const & transform);
    /// create new empty actor
    physx::PxRigidActor* CreateActor(ActorType type, Math::vec3 const& location, Math::quat const& orientation);
    /// deregister an actor
    void DiscardActor(ActorId id);

    /// connect to an instance of pvd
    void ConnectPVD();
    /// disconnect from pvd again
    void DisconnectPVD();
    /// connect to opvd-viewer and create OmniPVD if it answers, must happen before PxCreatePhysics
    bool SetupOmniPvd(Util::String const& address);
    /// send what OmniPVD recorded during the last step
    void FlushOmniPvd();

    /// these are implementations of PxSimulationEventCallback
    ///
    void onConstraintBreak(physx::PxConstraintInfo* constraints, physx::PxU32 count);
    ///
    void onWake(physx::PxActor** actors, physx::PxU32 count);
    ///
    void onSleep(physx::PxActor** actors, physx::PxU32 count);
    ///
    void onContact(const physx::PxContactPairHeader& pairHeader, const physx::PxContactPair* pairs, physx::PxU32 nbPairs);
    ///
    void onTrigger(physx::PxTriggerPair* pairs, physx::PxU32 count);
    ///

    void onAdvance(const physx::PxRigidBody*const* bodyBuffer, const physx::PxTransform* poseBuffer, const physx::PxU32 count) {}
};

extern PhysxState state;
}
