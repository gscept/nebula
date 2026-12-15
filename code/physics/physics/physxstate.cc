//------------------------------------------------------------------------------
//  physxstate.cc
//  (C) 2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "PxConfig.h"
#include "physicsinterface.h"
#include "physics/physxstate.h"
#include "physics/actorcontext.h"
#include "physics/jointcontext.h"
#include "physics/utils.h"
#include "PxPhysicsAPI.h"
#include "pvd/PxPvd.h"
#include "input/inputserver.h"
#include "input/keyboard.h"
#include "pvd/PxPvdTransport.h"
#include "PxSimulationEventCallback.h"
#include "profiling/profiling.h"
#include "omnipvd/PxOmniPvd.h"
#if N_PHYSX_OMNIPVD
#include "OmniPvdWriter.h"
#include "physics/omnipvdsocketstream.h"
#endif
#include "app/application.h"
#include "io/assignregistry.h"

using namespace physx;

namespace Physics
{
//------------------------------------------------------------------------------
/**
*/
PhysxState::PhysxState() : foundation(nullptr), physics(nullptr), pvd(nullptr), transport(nullptr), omniPvd(nullptr), omniPvdStream(nullptr), fetchingScene(InvalidIndex)
{
    // empty
}
//------------------------------------------------------------------------------
/**
*/
void
PhysxState::Setup()
{
    n_assert(foundation == nullptr);
    this->foundation = PxCreateFoundation(PX_PHYSICS_VERSION, this->allocator, this->errorCallback);
    n_assert2(this->foundation, "PxCreateFoundation failed!");

    this->pvd = PxCreatePvd(*this->foundation);    

    // OmniPVD streams to opvd-viewer whenever one is listening (off with -noomnipvd). It has no
    // late join, so the viewer has to run before the game: PhysX samples from PxCreatePhysics on
    Util::String omniPvdAddress = "127.0.0.1:5426";
    bool omniPvdEnabled = true;
    if (App::Application::HasInstance())
    {
        const Util::CommandLineArgs& args = App::Application::Instance()->GetCmdLineArgs();
        omniPvdEnabled = !args.GetBoolFlag("-noomnipvd");
        omniPvdAddress = args.GetString("-omnipvdaddress", omniPvdAddress);
    }
    if (omniPvdEnabled)
    {
        this->SetupOmniPvd(omniPvdAddress);
    }

    this->physics = PxCreatePhysics(PX_PHYSICS_VERSION, *this->foundation, PxTolerancesScale(), false, this->pvd, this->omniPvd);
    n_assert2(this->physics, "PxCreatePhysics failed!");

    if (this->omniPvd != nullptr && !this->omniPvd->startSampling())
    {
        n_warning("OmniPVD: could not start sampling\n");
    }

    if (!PxInitExtensions(*this->physics, this->pvd))
    {
        n_error("PxInitExtensions failed!");
    }

    // preallocate actors
    ActorContext::actors.Reserve(1024);
}


//------------------------------------------------------------------------------
/**
*/
void PhysxState::Shutdown()
{
   
    PxCloseExtensions();
    this->physics->release();
    this->physics = nullptr;
    if (this->omniPvd != nullptr)
    {
        this->omniPvd->release();
        this->omniPvd = nullptr;
    }
#if N_PHYSX_OMNIPVD
    if (this->omniPvdStream != nullptr)
    {
        this->omniPvdStream->closeStream();
        delete this->omniPvdStream;
        this->omniPvdStream = nullptr;
    }
#endif
    this->omniPvdRuntime.Close();
    if (this->pvd != nullptr)
    {
        this->DisconnectPVD();
        this->pvd->release();
        this->pvd = nullptr;
    }
    this->foundation->release();
    this->foundation = nullptr;
}

//------------------------------------------------------------------------------
/**
*/
void
PhysxState::ConnectPVD()
{
    if (!this->pvd->isConnected())
    {
        if (this->transport == nullptr)
        {
            this->transport = PxDefaultPvdSocketTransportCreate("127.0.0.1", 5425, 100);
        }
        this->pvd->connect(*this->transport, PxPvdInstrumentationFlag::eALL);
    }
}

//------------------------------------------------------------------------------
/**
    Streams OmniPVD to opvd-viewer at address (host:port), if one is listening
    there. PhysX loads the OmniPVD runtime library by its bare file name, which
    the executable's search path does not cover on Linux, so it is loaded from
    bin: first and PhysX then finds it among the loaded libraries.
*/
bool
PhysxState::SetupOmniPvd(Util::String const& address)
{
    n_assert(this->physics == nullptr);
#if !N_PHYSX_OMNIPVD
    n_warning("OmniPVD: not available, nebula was built without the PhysX sources next to it\n");
    return false;
#else
    Util::String host = address;
    uint16_t port = OmniPvdSocketStream::defaultPort;
    const IndexT colon = address.FindCharIndex(':');
    if (colon != InvalidIndex)
    {
        host = address.ExtractRange(0, colon);
        port = uint16_t(address.ExtractToEnd(colon + 1).AsInt());
    }

    // connect first: without a viewer OmniPVD is not created at all and costs nothing
    this->omniPvdStream = new OmniPvdSocketStream(host.AsCharPtr(), port);
    this->omniPvdStream->setQuiet(true);
    if (!this->omniPvdStream->openStream())
    {
        delete this->omniPvdStream;
        this->omniPvdStream = nullptr;
        return false;
    }

#if __WIN32__
    const char* runtimeName = "PVDRuntime_64.dll";
#else
    const char* runtimeName = "libPVDRuntime_64.so";
#endif
    OmniPvdWriter* writer = nullptr;
    this->omniPvdRuntime.SetPath(IO::URI(IO::AssignRegistry::Instance()->ResolveAssignsInString(Util::String::Sprintf("bin:%s", runtimeName))));
    if (!this->omniPvdRuntime.Load())
    {
        n_warning("OmniPVD: opvd-viewer is listening, but %s is not next to the executable\n", runtimeName);
    }
    else
    {
        this->omniPvd = PxCreateOmniPvd(*this->foundation);
        if (this->omniPvd == nullptr)
        {
            n_warning("OmniPVD: opvd-viewer is listening, but PhysX was built without OmniPVD support\n");
        }
        else
        {
            writer = this->omniPvd->getWriter();
            if (writer == nullptr)
            {
                n_warning("OmniPVD: could not get a writer from %s\n", runtimeName);
                this->omniPvd->release();
                this->omniPvd = nullptr;
            }
        }
    }
    if (writer == nullptr)
    {
        this->omniPvdStream->closeStream();
        delete this->omniPvdStream;
        this->omniPvdStream = nullptr;
        return false;
    }
    writer->setWriteStream(*this->omniPvdStream);
    n_printf("OmniPVD: streaming to opvd-viewer at %s:%d (-noomnipvd turns it off)\n", host.AsCharPtr(), port);
    return true;
#endif
}

//------------------------------------------------------------------------------
/**
*/
void
PhysxState::FlushOmniPvd()
{
#if N_PHYSX_OMNIPVD
    if (this->omniPvdStream != nullptr)
    {
        this->omniPvdStream->flush();
    }
#endif
}

//------------------------------------------------------------------------------
/**
*/
void
PhysxState::DisconnectPVD()
{
    if (pvd != nullptr && this->pvd->isConnected())
    {
        this->pvd->disconnect();
    }
}


// avoid warning about truncating the void
#pragma warning(push)
#pragma warning(disable: 4311)
#pragma warning(disable: 4302)
//------------------------------------------------------------------------------
/**
*/
void
PhysxState::onWake(physx::PxActor** actors, physx::PxU32 count)
{
    if (this->onWakeCallback.IsValid())
    {
        Util::StackArray<ActorId, 128> actorIds;
        actorIds.Reserve(count);
        for (physx::PxU32 i = 0; i < count; i++)
        {
            Ids::Id32 id = (Ids::Id32)(int64_t)actors[i]->userData;
            actorIds.Append(id);
        }
        this->onWakeCallback(actorIds.Begin(), actorIds.Size());
    }
}

//------------------------------------------------------------------------------
/**
*/
void
PhysxState::onSleep(physx::PxActor** actors, physx::PxU32 count)
{
    if (this->onSleepCallback.IsValid())
    {
        Util::StackArray<ActorId, 128> actorIds;
        actorIds.Reserve(count);
        for (physx::PxU32 i = 0; i < count; i++)
        {
            Ids::Id32 id = (Ids::Id32)(int64_t)actors[i]->userData;
            actorIds.Append(id);
        }
        this->onSleepCallback(actorIds.Begin(), actorIds.Size());
    }
}

//------------------------------------------------------------------------------
/**
*/
void
PhysxState::onContact(const physx::PxContactPairHeader& pairHeader, const physx::PxContactPair* pairs, physx::PxU32 nbPairs)
{
    PxRigidDynamic* baseDynamic = nullptr;
    ActorId actor0;
    if (!pairHeader.flags.isSet(PxContactPairHeaderFlag::eREMOVED_ACTOR_0))
    {
        actor0 = (Ids::Id32)(int64_t)pairHeader.actors[0]->userData;
        baseDynamic = pairHeader.actors[0]->is<PxRigidDynamic>();
    }
    ActorId actor1;

    if (!pairHeader.flags.isSet(PxContactPairHeaderFlag::eREMOVED_ACTOR_1))
    {
        actor1 = (Ids::Id32)(int64_t)pairHeader.actors[1]->userData;
        baseDynamic = baseDynamic == nullptr ? pairHeader.actors[1]->is<PxRigidDynamic>() : baseDynamic;
    }
    // this cant happen i guess, but who knows
    if (nbPairs > 0 && baseDynamic != nullptr && (actor0.id != Ids::InvalidId32 || actor1.id != Ids::InvalidId32))
    {
        const PxContactPair& contact = pairs[0];
        // lets just look at the first one for now
        if (!contact.flags.isSet(PxContactPairFlag::eACTOR_PAIR_HAS_FIRST_TOUCH))
        {
            return;
        }
        PxScene* pxScene = baseDynamic->getScene();
        n_assert(pxScene != nullptr);
        SizeT sceneIdx = (SizeT)(uint64_t)pxScene->userData;
        n_assert(this->activeSceneIds.FindIndex(sceneIdx) != InvalidIndex && this->activeScenes.IsValidIndex(sceneIdx));
        Scene& scene = this->activeScenes[sceneIdx];
        Physics::ContactEvent& event = scene.eventBuffer.Emplace();
        event.actor0 = actor0;
        event.actor1 = actor1;

        // extract first contact point for now

        PxContactPairPoint point;
        contact.extractContacts(&point, 1);
        event.impulse = Px2NebVec(point.impulse);
        event.normal = Px2NebVec(point.normal);
        event.position = Px2NebPoint(point.position);
        event.separation = point.separation;        
    }
}


//------------------------------------------------------------------------------
/**
    The entity a shape belongs to
*/
static uint64_t
ResolveEntity(ShapeId shape, ActorId actor)
{
    if (ActorContext::IsValidShape(shape))
    {
        uint64_t const entity = ActorContext::GetShape(shape).userData;
        if (entity != 0)
            return entity;
    }

    if (ActorContext::IsValid(actor))
        return ActorContext::GetActor(actor).userData;

    return 0;
}

//------------------------------------------------------------------------------
/**
    PhysX reports the trigger pairs of one scene at a time, from inside that scene's fetchResults, so
    every pair belongs to the scene Step is fetching. The pair's actors are not asked: a removed shape's
    actor may be gone with it (a level unloading).
*/
void
PhysxState::onTrigger(physx::PxTriggerPair* pairs, physx::PxU32 count)
{
    n_assert(this->fetchingScene != InvalidIndex && this->activeScenes.IsValidIndex(this->fetchingScene));
    Scene& scene = this->activeScenes[this->fetchingScene];

    for (physx::PxU32 i = 0; i < count; i++)
    {
        const PxTriggerPair& pair = pairs[i];

        ShapeId shapeId(Ids::InvalidId32);
        ActorId actorId(Ids::InvalidId32);
        ShapeId otherShapeId(Ids::InvalidId32);
        ActorId otherActorId(Ids::InvalidId32);

        if (!pair.flags.isSet(PxTriggerPairFlag::eREMOVED_SHAPE_TRIGGER))
        {
            shapeId = ShapeId((uint32_t)(uintptr_t)pair.triggerShape->userData);
            actorId = ActorId((uint32_t)(uintptr_t)pair.triggerActor->userData);
        }
        if (!pair.flags.isSet(PxTriggerPairFlag::eREMOVED_SHAPE_OTHER))
        {
            otherShapeId = ShapeId((uint32_t)(uintptr_t)pair.otherShape->userData);
            otherActorId = ActorId((uint32_t)(uintptr_t)pair.otherActor->userData);
        }

        TriggerEvent& event = scene.triggerEventBuffer.Emplace();
        event.shapeId = ActorContext::IsValidShape(shapeId) ? shapeId.id : Ids::InvalidId32;
        event.otherShapeId = ActorContext::IsValidShape(otherShapeId) ? otherShapeId.id : Ids::InvalidId32;
        event.entity = ResolveEntity(shapeId, actorId);
        event.otherEntity = ResolveEntity(otherShapeId, otherActorId);

        // PhysX reports a trigger pair as entering or leaving. There is no persist report
        event.status = pair.status == PxPairFlag::eNOTIFY_TOUCH_FOUND ? TriggerStatus_Enter : TriggerStatus_Exit;
    }
}

//------------------------------------------------------------------------------
/**
    PhysX reports a break from inside fetchResults, where the joint must not be released, so the break
    is only recorded here and handed on after the step. A joint created outside of the joint context does
    not name a record in its user data and is not reported.
*/
void
PhysxState::onConstraintBreak(physx::PxConstraintInfo* constraints, physx::PxU32 count)
{
    for (physx::PxU32 i = 0; i < count; i++)
    {
        if (constraints[i].type != PxConstraintExtIDs::eJOINT)
        {
            continue;
        }

        PxJoint* pxJoint = static_cast<PxJoint*>(constraints[i].externalReference);
        ConstraintId const id((Ids::Id32)(uintptr_t)pxJoint->userData);
        if (!JointContext::IsValid(id) || JointContext::GetJoint(id).joint != pxJoint)
        {
            continue;
        }

        PxScene* pxScene = pxJoint->getScene();
        n_assert(pxScene != nullptr);
        SizeT sceneIdx = (SizeT)(uint64_t)pxScene->userData;
        n_assert(this->activeSceneIds.FindIndex(sceneIdx) != InvalidIndex && this->activeScenes.IsValidIndex(sceneIdx));
        Scene& scene = this->activeScenes[sceneIdx];

        JointBreakEvent& event = scene.jointBreakBuffer.Emplace();
        event.joint = id;
        event.userData = JointContext::GetJoint(id).desc.userData;
    }
}


#pragma warning(pop)

//------------------------------------------------------------------------------
/**
*/
physx::PxRigidActor*
PhysxState::CreateActor(ActorType type, Math::mat4 const& transform)
{
    Math::vec3 outScale; Math::quat outRotation; Math::vec3 outTranslation;
    Math::decompose(transform, outScale, outRotation, outTranslation);
    if (Math::nearequal(outScale, Math::_plus1, 0.00001f))
    {
        // decompose sometimes gets rounding errors that can mess up a uniform scale.
        outScale = Math::_plus1;
    }
    n_assert2(outScale == Math::_plus1, "Cant scale physics actors");
    return CreateActor(type, outTranslation, outRotation);
}

//------------------------------------------------------------------------------
/**
*/
physx::PxRigidActor*
PhysxState::CreateActor(ActorType type, Math::vec3 const& location, Math::quat const& orientation)
{
    PxTransform pxTrans(Neb2PxVec(location), Neb2PxQuat(orientation));
    switch (type)
    {
        case ActorType::Dynamic:
        {
            PxRigidActor* actor = this->physics->createRigidDynamic(pxTrans);
            actor->setActorFlag(physx::PxActorFlag::eSEND_SLEEP_NOTIFIES, true);
            return actor;
        }
        break;
        case ActorType::Kinematic:
        {
            PxRigidDynamic* actor = this->physics->createRigidDynamic(pxTrans);
            actor->setRigidBodyFlag(PxRigidBodyFlag::eKINEMATIC, true);
            return actor;
        }
        break;
        case ActorType::Static:
            return this->physics->createRigidStatic(pxTrans);
        break;
    }
    n_error("unhandled actor type");
    return nullptr;
}

//------------------------------------------------------------------------------
/**
*/
void 
PhysxState::DiscardActor(ActorId id)
{
    IndexT idx = this->awakeActors.FindIndex(id.id);

    if (idx != InvalidIndex)
    {
        this->awakeActors.EraseAtIndex(idx);
    }
}

//------------------------------------------------------------------------------
/**
    Fills the scene with the actors PhysX reports active
*/
static void 
CollectActiveActors(Physics::Scene& scene)
{
    uint32_t activeActorCount = 0;
    PxActor** activeActors = scene.scene->getActiveActors(activeActorCount);
    scene.activeActors.Clear();
    for (uint32_t i = 0; i < activeActorCount; i++)
    {
        Ids::Id32 id = (Ids::Id32)(int64_t)activeActors[i]->userData;
        scene.activeActors.Add(id);
    }
}

//------------------------------------------------------------------------------
/**
*/
static void
PreSceneUpdates(Physics::Scene& scene)
{
    scene.activeActors.Clear();
    scene.eventBuffer.Reset();
    scene.triggerEventBuffer.Reset();
    scene.jointBreakBuffer.Reset();
}

//------------------------------------------------------------------------------
/**
*/
static void
PostSceneUpdates(Physics::Scene& scene)
{
    if (scene.updateFunction != nullptr)
    {
        for (Ids::Id32 id : scene.activeActors.KeysAsArray())
        {
            Actor& actor = ActorContext::GetActor(id);
            (*scene.updateFunction)(actor);
        }
    }
    if (scene.eventCallback != nullptr)
    {
        (*scene.eventCallback)(scene.eventBuffer);
    }
    if (scene.triggerEventCallback != nullptr)
    {
        (*scene.triggerEventCallback)(scene.triggerEventBuffer);
    }
    if (scene.jointBreakCallback != nullptr && !scene.jointBreakBuffer.IsEmpty())
    {
        (*scene.jointBreakCallback)(scene.jointBreakBuffer);
    }
}
//------------------------------------------------------------------------------
/**
*/
void
PhysxState::Step(Timing::Time delta)
{
    for (IndexT Id : this->activeSceneIds)
    {
        Step(delta, Id);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
PhysxState::Step(Timing::Time delta, IndexT sceneId)
{
    N_MARKER_BEGIN(PhysicsStep, Physics);
#if NEBULA_DEBUG
    if (Input::InputServer::HasInstance() && Input::InputServer::Instance()->GetDefaultKeyboard()->KeyDown(Input::Key::F3))
    {
        if (!this->pvd->isConnected()) this->ConnectPVD();
        else this->DisconnectPVD();
    }
#endif

    n_assert(this->activeSceneIds.FindIndex(sceneId) != InvalidIndex);
    Physics::Scene& scene = this->activeScenes[sceneId];

    PreSceneUpdates(scene);
    scene.scene->simulate(delta);
    this->fetchingScene = sceneId;
    scene.scene->fetchResults(true);
    this->fetchingScene = InvalidIndex;
    this->FlushOmniPvd();
    if (scene.updateFunction != nullptr)
    {
        CollectActiveActors(scene);
    }
    PostSceneUpdates(scene);
    N_MARKER_END();
}

PhysxState state;
}
