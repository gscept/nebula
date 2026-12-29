//------------------------------------------------------------------------------
//  graphicsmanager.cc
//  (C) 2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "application/stdneb.h"
#include "graphicsmanager.h"
#include "graphicsfeature/runtimeattach.h"
#include "graphics/graphicsentity.h"
#include "graphics/graphicsserver.h"
#include "models/modelcontext.h"
#include "visibility/visibilitycontext.h"
#include "raytracing/raytracingcontext.h"
#include "characters/charactercontext.h"
#include "coreanimation/animclip.h"
#include "game/gameserver.h"
#include "basegamefeature/components/basegamefeature.h"
#include "basegamefeature/components/position.h"
#include "basegamefeature/components/orientation.h"
#include "basegamefeature/components/scale.h"
#include "io/jsonreader.h"
#include "io/jsonwriter.h"
#include "io/ioserver.h"
#include "lighting/lightcontext.h"
#include "decals/decalcontext.h"
#include "particles/particlecontext.h"
#include "gi/ddgicontext.h"
#include "terrain/terraincontext.h"
#include "fog/volumetricfogcontext.h"
#include "graphics/environmentcontext.h"
#include "graphicsfeature/graphicsfeatureunit.h"
#if WITH_NEBULA_EDITOR
#include "graphicsfeature/editor/graphicseditor.h"
#endif
#include "vegetation/vegetationcontext.h"

#include "nflatbuffer/nebula_flat.h"
#include "nflatbuffer/flatbufferinterface.h"
#include "flat/render/terrainresource.h"
#include "graphicsfeature/terrain/terrainfile.h"

namespace GraphicsFeature
{

__ImplementClass(GraphicsFeature::GraphicsManager, 'GrMa', Game::Manager);

//------------------------------------------------------------------------------
/**
*/
GraphicsManager::GraphicsManager() = default;

//------------------------------------------------------------------------------
/**
*/
GraphicsManager::~GraphicsManager() = default;

//------------------------------------------------------------------------------
/**
    A character component names its skeleton and animation as a URN, folder:file:type, and the
    loader reads the file that was exported to. A name that is not a URN of the type is taken as
    the export path it already is
*/
static Resources::ResourceName
CharacterResourceFile(const Resources::ResourceName& name, const char* type)
{
    const IO::Path path = IO::Path::Parse(name.Value());
    if (path.IsFile() && path.GetType() == type)
        return path.ExportURI().AsString();
    return name;
}

//------------------------------------------------------------------------------
/**
*/
void
RegisterModelEntity(
    Graphics::GraphicsEntityId const gid,
    Resources::ResourceName const res,
    uint const stage,
    bool const raytracing,
    Math::mat4 const& t
)
{
    IO::Path modelURN = IO::Path::Parse(res.Value());
    if (!modelURN.IsFile() || modelURN.GetType() != "mdl")
    {
        // Scenes can hold references from before resources were URNs, like absolute file paths. They get the same
        // model as one whose file is missing, and the component keeps its reference
        n_warning("GraphicsManager: '%s' is not a model resource (folder:file:mdl), showing the error model\n", res.Value());
        modelURN = IO::Path::File("system", "error", "mdl");
    }
    Models::ModelContext::RegisterEntity(gid);
    Models::ModelContext::Setup(
        gid,
        modelURN,
        "NONE",
        [gid, modelURN, raytracing, t]()
        {
            if (!Graphics::GraphicsServer::Instance()->IsValidGraphicsEntity(gid))
                return;
            Visibility::ObservableContext::RegisterEntity(gid);
            Models::ModelContext::SetTransform(gid, t);
            Visibility::ObservableContext::Setup(gid, Visibility::VisibilityEntityType::Model);
            if (raytracing && CoreGraphics::RayTracingSupported)
            {
                Raytracing::RaytracingContext::RegisterEntity(gid);
                Raytracing::RaytracingContext::SetupModel(gid, CoreGraphics::BlasInstanceFlags::NoFlags, 0xFF);
            }
        },
        stage
    );
}

//------------------------------------------------------------------------------
/**
    The particle context registers the entity with the model and visibility contexts once the
    effect is loaded, so they are only let go of when that happened
*/
void
DeregisterParticleEntity(Particle const* particle)
{
    if ((Graphics::GraphicsEntityId)particle->graphicsEntityId == Graphics::InvalidGraphicsEntityId)
    {
        return;
    }
    if (Visibility::ObservableContext::IsEntityRegistered(particle->graphicsEntityId))
    {
        Visibility::ObservableContext::DeregisterEntity(particle->graphicsEntityId);
    }
    if (Models::ModelContext::IsEntityRegistered(particle->graphicsEntityId))
    {
        Models::ModelContext::DeregisterEntity(particle->graphicsEntityId);
    }
    if (Particles::ParticleContext::IsEntityRegistered(particle->graphicsEntityId))
    {
        Particles::ParticleContext::DeregisterEntity(particle->graphicsEntityId);
    }
    Graphics::DestroyEntity(particle->graphicsEntityId);
}

//------------------------------------------------------------------------------
/**
*/
void
DeregisterModelEntity(ModelRuntime const* runtime)
{
    if ((Graphics::GraphicsEntityId)runtime->graphicsEntityId == Graphics::InvalidGraphicsEntityId)
        return;

    if (Characters::CharacterContext::IsEntityRegistered(runtime->graphicsEntityId))
    {
        Characters::CharacterContext::DeregisterEntity(runtime->graphicsEntityId);
    }
    if (Raytracing::RaytracingContext::IsEntityRegistered(runtime->graphicsEntityId))
    {
        Raytracing::RaytracingContext::DeregisterEntity(runtime->graphicsEntityId);
    }
    if (Visibility::ObservableContext::IsEntityRegistered(runtime->graphicsEntityId))
    {
        Visibility::ObservableContext::DeregisterEntity(runtime->graphicsEntityId);
    }
    if (Models::ModelContext::IsEntityRegistered(runtime->graphicsEntityId))
    {
        Models::ModelContext::DeregisterEntity(runtime->graphicsEntityId);
    }

    Graphics::DestroyEntity(runtime->graphicsEntityId);
}

//------------------------------------------------------------------------------
/**
*/
void
DeregisterLight(Graphics::GraphicsEntityId gfxId)
{
    if (gfxId == Graphics::InvalidGraphicsEntityId)
        return;

    if (Lighting::LightContext::IsEntityRegistered(gfxId))
    {
        Lighting::LightContext::DeregisterEntity(gfxId);
    }
    Graphics::DestroyEntity(gfxId);
}

//------------------------------------------------------------------------------
/**
*/
void
DeregisterDecal(Graphics::GraphicsEntityId gfxId)
{
    if (gfxId == Graphics::InvalidGraphicsEntityId)
        return;

    if (Decals::DecalContext::IsEntityRegistered(gfxId))
    {
        Decals::DecalContext::DeregisterEntity(gfxId);
    }
    Graphics::DestroyEntity(gfxId);
}

//------------------------------------------------------------------------------
/**
*/
void
DeregisterTerrain(Graphics::GraphicsEntityId gfxId)
{
    if (gfxId == Graphics::InvalidGraphicsEntityId)
        return;

    if (Vegetation::VegetationContext::IsEntityRegistered(gfxId))
        Vegetation::VegetationContext::DeregisterEntity(gfxId);
    if (::Terrain::TerrainContext::IsEntityRegistered(gfxId))
        ::Terrain::TerrainContext::DeregisterEntity(gfxId);
    Graphics::DestroyEntity(gfxId);
}

// What the renderer uses without an Environment, and which Environment is in use
struct
{
    uint active = 0;
    uint counter = 0;
    Math::quat orientation;

    Math::point sunDirection;
    Math::vec3 sunColor;
    float sunIntensity;
    float viewportLightIntensity = 0.0f;
    Math::vec3 skyLight;
    Resources::ResourceId skyTexture = Resources::InvalidResourceId;
    float exposure;
    bool filmicToneMapping;
    bool toneMapping;
    Graphics::EnvironmentContext::Outline outline;
    Graphics::EnvironmentContext::DistanceFog distanceFog;
    Math::vec3 fogColor;
    float fogTurbidity;
    Fog::VolumetricFogContext::HeightFog heightFog;
} environmentState;

//------------------------------------------------------------------------------
/**
    Points the sun, and the light of the editor's viewport, from a direction
*/
static void
SetSunDirection(const Math::vec3& direction)
{
    const float azimuth = atan2f(direction.z, direction.x);
    // the light's transform is not defined right at the zenith
    const float zenith = Math::max(Math::acos(Math::clamp(direction.y, -1.0f, 1.0f)), 0.001f);
    Lighting::LightContext::SetTransform(GraphicsFeatureUnit::Instance()->globalLight, azimuth, zenith);
#if WITH_NEBULA_EDITOR
    const Graphics::GraphicsEntityId viewportLight = GraphicsViewportPanel::GetViewportLight();
    if (viewportLight != Graphics::InvalidGraphicsEntityId && Lighting::LightContext::IsEntityRegistered(viewportLight))
    {
        Lighting::LightContext::SetTransform(viewportLight, azimuth, zenith);
    }
#endif
}

//------------------------------------------------------------------------------
/**
    The light of the editor's viewport is in all views and much brighter than the sun of an
    Environment can be. Returns the intensity it had
*/
static float
SetViewportLightIntensity(const float intensity)
{
    float previous = 0.0f;
#if WITH_NEBULA_EDITOR
    const Graphics::GraphicsEntityId viewportLight = GraphicsViewportPanel::GetViewportLight();
    if (viewportLight != Graphics::InvalidGraphicsEntityId && Lighting::LightContext::IsEntityRegistered(viewportLight))
    {
        previous = Lighting::LightContext::GetIntensity(viewportLight);
        Lighting::LightContext::SetIntensity(viewportLight, intensity);
    }
#endif
    return previous;
}

//------------------------------------------------------------------------------
/**
    The sun of an Environment shines along the negative z axis
*/
static void
SetSunOrientation(const Math::quat& orientation)
{
    environmentState.orientation = orientation;
    SetSunDirection(Math::xyz(Math::rotationquat(orientation).z_axis()));
}

//------------------------------------------------------------------------------
/**
    Shows a panorama as the sky, or the atmosphere if there is none
*/
static void
SetSkyTexture(const Resources::ResourceName& name)
{
    Graphics::EnvironmentContext::SetSkyTexture(CoreGraphics::InvalidTextureId);
    if (environmentState.skyTexture != Resources::InvalidResourceId)
    {
        Resources::DiscardResource(environmentState.skyTexture);
        environmentState.skyTexture = Resources::InvalidResourceId;
    }
    if (!name.IsValid())
    {
        return;
    }
    environmentState.skyTexture = Resources::CreateResource(IO::Path::Parse(name.Value()), "environment", nullptr, nullptr, { .immediate = true, .stream = false });
    if (environmentState.skyTexture != Resources::InvalidResourceId)
    {
        Graphics::EnvironmentContext::SetSkyTexture(CoreGraphics::TextureId(environmentState.skyTexture));
    }
}

//------------------------------------------------------------------------------
/**
    Goes back to the renderer's own settings, unless another Environment has taken over already
*/
void
DeregisterEnvironment(const Environment* environment)
{
    if (environment->handle == 0 || environment->handle != environmentState.active)
    {
        return;
    }

    const Graphics::GraphicsEntityId sun = GraphicsFeatureUnit::Instance()->globalLight;
    environmentState.active = 0;
    SetSunDirection(Math::vec3(environmentState.sunDirection.x, environmentState.sunDirection.y, environmentState.sunDirection.z));
    Lighting::LightContext::SetColor(sun, environmentState.sunColor);
    Lighting::LightContext::SetIntensity(sun, environmentState.sunIntensity);
    SetViewportLightIntensity(environmentState.viewportLightIntensity);
    Graphics::EnvironmentContext::SetSkyLight(environmentState.skyLight);
    SetSkyTexture(Resources::ResourceName());
    Graphics::EnvironmentContext::SetExposure(environmentState.exposure);
    Graphics::EnvironmentContext::SetFilmicToneMapping(environmentState.filmicToneMapping);
    Graphics::EnvironmentContext::SetToneMapping(environmentState.toneMapping);
    Graphics::EnvironmentContext::SetOutline(environmentState.outline);
    Graphics::EnvironmentContext::SetDistanceFog(environmentState.distanceFog);
    Fog::VolumetricFogContext::SetGlobalFogAbsorption(environmentState.fogColor);
    Fog::VolumetricFogContext::SetGlobalFogTurbidity(environmentState.fogTurbidity);
    Fog::VolumetricFogContext::SetGlobalHeightFog(environmentState.heightFog);
}

//------------------------------------------------------------------------------
/**
*/
void
DeregisterDDGIVolume(Graphics::GraphicsEntityId gfxId)
{
    if (gfxId == Graphics::InvalidGraphicsEntityId)
        return;

    if (GI::DDGIContext::IsEntityRegistered(gfxId))
    {
        GI::DDGIContext::DeregisterEntity(gfxId);
    }
    Graphics::DestroyEntity(gfxId);
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::OnDecay()
{
    N_MARKER_BEGIN(GraphicsManagerOnDecay, Game);
    Game::World* world = Game::GetWorld(WORLD_DEFAULT);

    Game::ComponentDecayBuffer const particleDecayBuffer = world->GetDecayBuffer(Game::GetComponentId<Particle>());
    Particle* particleData = (Particle*)particleDecayBuffer.buffer;
    for (int i = 0; i < particleDecayBuffer.size; i++)
    {
        DeregisterParticleEntity(particleData + i);
    }

    Game::ComponentDecayBuffer const decalDecayBuffer = world->GetDecayBuffer(Game::GetComponentId<Decal>());
    Decal* decalData = (Decal*)decalDecayBuffer.buffer;
    for (int i = 0; i < decalDecayBuffer.size; i++)
    {
        Decal* decal = decalData + i;
        DeregisterDecal(decal->graphicsEntityId);
    }

    Game::ComponentDecayBuffer const ddgiVolumeDecayBuffer = world->GetDecayBuffer(Game::GetComponentId<DDGIVolume>());
    DDGIVolume* ddgiVolumeData = (DDGIVolume*)ddgiVolumeDecayBuffer.buffer;
    for (int i = 0; i < ddgiVolumeDecayBuffer.size; i++)
    {
        DDGIVolume* volume = ddgiVolumeData + i;
        DeregisterDDGIVolume(volume->graphicsEntityId);
    }

    Game::ComponentDecayBuffer const terrainDecayBuffer = world->GetDecayBuffer(Game::GetComponentId<Terrain>());
    Terrain* terrainData = (Terrain*)terrainDecayBuffer.buffer;
    for (int i = 0; i < terrainDecayBuffer.size; i++)
        DeregisterTerrain((terrainData + i)->graphicsEntityId);

    Game::ComponentDecayBuffer const environmentDecayBuffer = world->GetDecayBuffer(Game::GetComponentId<Environment>());
    Environment* environmentData = (Environment*)environmentDecayBuffer.buffer;
    for (int i = 0; i < environmentDecayBuffer.size; i++)
    {
        DeregisterEnvironment(environmentData + i);
    }
    N_MARKER_END();
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::InitUpdateModelTransformProcessor()
{
    Game::World* world = Game::GetWorld(WORLD_DEFAULT);
    Game::ProcessorBuilder(world, "GraphicsManager.UpdateModelTransforms"_atm)
        .Excluding<Game::Static>()
        // .Async(true) // TODO: Should be able to be async, since two entities should not share transforms in model context
        .Func(
            [](Game::World* world,
               Game::Position const& pos,
               Game::Orientation const& orient,
               Game::Scale const& scale,
               GraphicsFeature::ModelRuntime const& runtime)
            {
                Math::mat4 worldTransform = Math::trs(pos, orient, scale);
                Models::ModelContext::SetTransform(runtime.graphicsEntityId, worldTransform);
            }
        )
        .Build();
}

//------------------------------------------------------------------------------
/**
    The graphics entity of a skeleton bone's character and the index of its joint, false while the character isn't
    set up with its skeleton or has no joint of the name
*/
static bool
FindSkeletonBoneJoint(Game::World* world, SkeletonBone const& bone, Graphics::GraphicsEntityId& outCharacter, IndexT& outJoint)
{
    if (!world->IsValid(bone.character) || !world->HasComponent<ModelRuntime>(bone.character))
    {
        return false;
    }
    const Graphics::GraphicsEntityId gid = world->GetComponent<ModelRuntime>(bone.character).graphicsEntityId;
    if (gid == Graphics::InvalidGraphicsEntityId || !Characters::CharacterContext::IsEntityRegistered(gid))
    {
        return false;
    }
    const Characters::SkeletonId skeleton = Characters::CharacterContext::GetSkeleton(gid);
    if (skeleton == Characters::InvalidSkeletonId)
    {
        return false;
    }
    outCharacter = gid;
    outJoint = Characters::SkeletonGetJointIndex(skeleton, bone.joint);
    return outJoint != InvalidIndex;
}

//------------------------------------------------------------------------------
/**
    A skeleton bone sets its joint after the physics of the frame. The joint is set in the model space of the
    transform the model context has for the character, which is the one the next frame draws it with, so the skin
    is drawn where the bone entity is. The joints are read by the next frame's character update
*/
void
GraphicsManager::InitUpdateSkeletonBoneProcessor()
{
    Game::World* world = Game::GetWorld(WORLD_DEFAULT);
    Game::ProcessorBuilder(world, "GraphicsManager.UpdateSkeletonBones"_atm)
        .On("OnEndFrame")
        .Func(
            [](Game::World* world,
               Game::Position const& pos,
               Game::Orientation const& orient,
               Game::Scale const& scale,
               GraphicsFeature::SkeletonBone const& bone)
            {
                Graphics::GraphicsEntityId character;
                IndexT joint;
                if (!FindSkeletonBoneJoint(world, bone, character, joint))
                {
                    return;
                }
                const Math::mat4 model = Models::ModelContext::GetTransform(character);
                Characters::CharacterContext::SetJointOverride(character, joint, Math::inverse(model) * Math::trs(pos, orient, scale));
            }
        )
        .Build();
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::DecaySkeletonBone(Game::World* world, Game::Entity entity, SkeletonBone* bone)
{
    Graphics::GraphicsEntityId character;
    IndexT joint;
    if (FindSkeletonBoneJoint(world, *bone, character, joint))
    {
        Characters::CharacterContext::ClearJointOverride(character, joint);
    }
}

//------------------------------------------------------------------------------
/**
    A particle effect follows its entity like a model, the particle context reads the world
    transform from the model context
*/
void
GraphicsManager::InitUpdateParticleTransformProcessor()
{
    Game::World* world = Game::GetWorld(WORLD_DEFAULT);
    Game::ProcessorBuilder(world, "GraphicsManager.UpdateParticleTransforms"_atm)
        .Excluding<Game::Static>()
        .Func(
            [](Game::World* world,
               Game::Position const& pos,
               Game::Orientation const& orient,
               Game::Scale const& scale,
               GraphicsFeature::Particle const& particle)
            {
                Math::mat4 worldTransform = Math::trs(pos, orient, scale);
                Models::ModelContext::SetTransform(particle.graphicsEntityId, worldTransform);
            }
        )
        .Build();
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::InitUpdateLightTransformProcessor()
{
    Game::World* world = Game::GetWorld(WORLD_DEFAULT);

    Game::ProcessorBuilder(world, "GraphicsManager.UpdatePointLightPositions"_atm)
        .On("OnEndFrame")
        .Excluding<Game::Static>()
        .Func(
            [](Game::World* world, Game::Position const& pos, GraphicsFeature::PointLightRuntime const& runtime)
            {
                Lighting::LightContext::SetPosition(runtime.graphicsEntityId, pos);
            }
        )
        .Build();

    Game::ProcessorBuilder(world, "GraphicsManager.UpdateSpotLightTransform"_atm)
        .On("OnEndFrame")
        .Excluding<Game::Static>()
        .Func(
            [](Game::World* world,
               Game::Position const& pos,
               Game::Orientation const& rot,
               GraphicsFeature::SpotLightRuntime const& runtime)
            {
                Lighting::LightContext::SetPosition(runtime.graphicsEntityId, pos);
                Lighting::LightContext::SetRotation(runtime.graphicsEntityId, rot);
            }
        )
        .Build();

    Game::ProcessorBuilder(world, "GraphicsManager.UpdateAreaLightTransform"_atm)
        .On("OnEndFrame")
        .Excluding<Game::Static>()
        .Func(
            [](Game::World* world,
               Game::Position const& pos,
               Game::Orientation const& rot,
               Game::Scale const& scale,
               GraphicsFeature::AreaLightRuntime const& runtime)
            {
                Lighting::LightContext::SetPosition(runtime.graphicsEntityId, pos);
                Lighting::LightContext::SetRotation(runtime.graphicsEntityId, rot);
                Lighting::LightContext::SetScale(runtime.graphicsEntityId, scale);
            }
        )
        .Build();

    Game::ProcessorBuilder(world, "GraphicsManager.UpdateDirectionalLightTransform"_atm)
        .On("OnEndFrame")
        .Excluding<Game::Static>()
        .Func(
            [](Game::World* world,
               Game::Orientation const& rot,
               GraphicsFeature::DirectionalLightRuntime const& runtime)
            {
                const Math::vec3 direction = Math::xyz(Math::rotationquat(rot).z_axis());
                const float azimuth = atan2f(direction.z, direction.x);
                const float zenith = Math::max(Math::acos(Math::clamp(direction.y, -1.0f, 1.0f)), 0.001f);
                Lighting::LightContext::SetTransform(runtime.graphicsEntityId, azimuth, zenith);
            }
        )
        .Build();
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::InitUpdateDecalTransformProcessor()
{
    Game::World* world = Game::GetWorld(WORLD_DEFAULT);

    Game::ProcessorBuilder(world, "GraphicsManager.UpdateDecalTransform"_atm)
        .On("OnEndFrame")
        .Excluding<Game::Static>()
        .Func(
            [](Game::World* world,
               Game::Position const& pos,
               Game::Orientation const& rot,
               Game::Scale const& scale,
               GraphicsFeature::Decal const& decal)
            {
                Math::mat4 transform = Math::trs(pos, rot, scale);
                Decals::DecalContext::SetTransform(decal.graphicsEntityId, transform);
            }
        )
        .Build();
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::InitUpdateDDGIVolumeTransformProcessor()
{
    Game::World* world = Game::GetWorld(WORLD_DEFAULT);

    Game::ProcessorBuilder(world, "GraphicsManager.UpdateDDGIVolumeTransform"_atm)
        .On("OnEndFrame")
        .Excluding<Game::Static>()
        .Func(
            [](Game::World* world,
               Game::Position const& pos,
               Game::Orientation const& rot,
               Game::Scale const& scale,
               GraphicsFeature::DDGIVolume const& volume)
            {
                Math::mat4 transform = Math::trs(pos, rot, scale);
                GI::DDGIContext::SetPosition(volume.graphicsEntityId, pos);
                GI::DDGIContext::SetSize(volume.graphicsEntityId, scale);
            }
        )
        .Build();
}

//------------------------------------------------------------------------------
/**
    The sun only moves when the entity has been turned, what the editor's environment panel has set
    stays until then
*/
void
GraphicsManager::InitUpdateEnvironmentProcessor()
{
    Game::World* world = Game::GetWorld(WORLD_DEFAULT);
    Game::ProcessorBuilder(world, "GraphicsManager.UpdateEnvironment"_atm)
        .On("OnEndFrame")
        .Excluding<Game::Static>()
        .Func(
            [](Game::World* world, Game::Orientation const& rot, GraphicsFeature::Environment const& environment)
            {
                if (environment.handle == environmentState.active && !(Math::quat(rot) == environmentState.orientation))
                {
                    SetSunOrientation(rot);
                }
            }
        )
        .Build();
}

//------------------------------------------------------------------------------
/**
*/
static void
SetupCharacter(Game::World* world, Game::Entity entity, Model const& model, Graphics::GraphicsEntityId const gid, Skeleton const& skeleton)
{
    if (!Characters::CharacterContext::IsEntityRegistered(gid))
        Characters::CharacterContext::RegisterEntity(gid);

    // a named skeleton without its animation, or the other way around, is not a character setup,
    // and a model that names files that are not there falls back to the ones packaged with it
    if (skeleton.skeleton.IsValid() && skeleton.anim.IsValid())
    {
        const Resources::ResourceName skeletonFile = CharacterResourceFile(skeleton.skeleton, "ske");
        const Resources::ResourceName animFile = CharacterResourceFile(skeleton.anim, "ani");
        if (IO::FileExists(skeletonFile.Value()) && IO::FileExists(animFile.Value()))
        {
            Characters::CharacterContext::Setup(gid, skeletonFile, skeleton.skinIndex, animFile, 0, "NONE");
        }
        else
        {
            n_warning("Model '%s' names the skeleton '%s' and animation '%s', which are not there\n", model.resource.Value(),
                      skeleton.skeleton.Value(), skeleton.anim.Value());
            Characters::CharacterContext::SetupFromModel(gid, IO::Path::Parse(model.resource.Value()), "NONE", true);
        }
    }
    else
    {
        // a skinned model with no files named uses the ones packaged with it
        Characters::CharacterContext::SetupFromModel(gid, IO::Path::Parse(model.resource.Value()), "NONE", true);
    }

    if (world->HasComponent<AnimatorRuntime>(entity))
        world->SetComponent(entity, AnimatorRuntime());
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::InitCharacterProcessors()
{
    Game::World* world = Game::GetWorld(WORLD_DEFAULT);

    Game::ProcessorBuilder(world, "GraphicsManager.SetupCharacters"_atm)
        .Order(5)
        .Func(
            [](Game::World* world,
               Game::Entity entity,
               GraphicsFeature::Model const& model,
               GraphicsFeature::ModelRuntime const& runtime,
               GraphicsFeature::Skeleton const& skeleton)
            {
                const Graphics::GraphicsEntityId gid(runtime.graphicsEntityId);
                if (gid == Graphics::InvalidGraphicsEntityId)
                    return;
                if (!Models::ModelContext::IsEntityRegistered(gid) || !Models::ModelContext::IsLoaded(gid))
                    return;
                // the model's load callback registers it for visibility later in the frame than
                // the loaded flag turns, and a character cannot be made before the entity is
                // observable, which is what the callback completes
                if (!Visibility::ObservableContext::IsEntityRegistered(gid))
                    return;
                if (Characters::CharacterContext::IsEntityRegistered(gid))
                    return;

                SetupCharacter(world, entity, model, gid, skeleton);
            }
        )
        .Build();

    Game::ProcessorBuilder(world, "GraphicsManager.RepairCharacter"_atm)
        .Order(6)
        .OnlyModified()
        .Func(
            [](Game::World* world,
               Game::Entity entity,
               GraphicsFeature::Model const& model,
               GraphicsFeature::ModelRuntime const& runtime,
               GraphicsFeature::Skeleton const& skeleton)
            {
                const Graphics::GraphicsEntityId gid(runtime.graphicsEntityId);
                if (gid == Graphics::InvalidGraphicsEntityId)
                    return;
                if (!Models::ModelContext::IsEntityRegistered(gid) || !Models::ModelContext::IsLoaded(gid))
                    return;
                if (!Visibility::ObservableContext::IsEntityRegistered(gid))
                    return;
                if (!Characters::CharacterContext::IsEntityRegistered(gid))
                    return;

                SetupCharacter(world, entity, model, gid, skeleton);
            }
        )
        .Build();

    Game::ProcessorBuilder(world, "GraphicsManager.AnimateEntities"_atm)
        .Order(10)
        .Func(
            [](Game::World* world,
               GraphicsFeature::Animator const& animator,
               GraphicsFeature::AnimatorRuntime& applied,
               GraphicsFeature::ModelRuntime const& runtime)
            {
                const Graphics::GraphicsEntityId gid(runtime.graphicsEntityId);
                if (gid == Graphics::InvalidGraphicsEntityId || !Characters::CharacterContext::IsEntityRegistered(gid))
                    return;

                if (!animator.play)
                {
                    // stopping is done once, so the frame after does not keep taking the track back
                    if (applied.appliedPlay || applied.appliedStarted)
                        Characters::CharacterContext::StopTrack(gid, 0, 0.0f);
                    applied = AnimatorRuntime();
                    applied.appliedPlay = false;
                    return;
                }

                if (applied.appliedStarted)
                {
                    const IndexT playing = Characters::CharacterContext::GetPlayingClip(gid, 0);
                    if (playing != applied.appliedClipIndex)
                        return;

                    if (animator.clipIndex != applied.appliedClipIndex || animator.loop != applied.appliedLoop)
                    {
                        Characters::CharacterContext::PlayClip(gid, nullptr, animator.clipIndex, 0,
                            Characters::EnqueueMode::Replace, 1.0f, animator.loop ? 0 : 1, 0.0f, 0.0f, 0.0f, 0.0f, animator.speed);
                        applied.appliedClipIndex = animator.clipIndex;
                        applied.appliedLoop = animator.loop;
                        applied.appliedSpeed = animator.speed;
                    }
                    else if (animator.speed != applied.appliedSpeed)
                    {
                        Characters::CharacterContext::SetTrackTimeFactor(gid, 0, animator.speed);
                        applied.appliedSpeed = animator.speed;
                    }
                    return;
                }

                // The first play since the character was made: the animator only starts its clip when that
                // one is actually on the model
                Util::FixedArray<CoreAnimation::AnimClip> clips;
                Characters::CharacterContext::QueryClips(gid, clips);
                if (animator.clipIndex < 0 || animator.clipIndex >= (IndexT)clips.Size())
                    return;

                Characters::CharacterContext::PlayClip(gid, nullptr, animator.clipIndex, 0,
                    Characters::EnqueueMode::Replace, 1.0f, animator.loop ? 0 : 1, 0.0f, 0.0f, 0.0f, 0.0f, animator.speed);
                applied.appliedClipIndex = animator.clipIndex;
                applied.appliedLoop = animator.loop;
                applied.appliedPlay = true;
                applied.appliedStarted = true;
                applied.appliedSpeed = animator.speed;
            }
        )
        .Build();
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::InitLightSettingsProcessors()
{
    Game::World* world = Game::GetWorld(WORLD_DEFAULT);

    Game::ProcessorBuilder(world, "GraphicsManager.ReapplyPointLight"_atm)
        .OnlyModified()
        .Func(
            [](Game::World* world, GraphicsFeature::PointLight const& light, GraphicsFeature::PointLightRuntime const& runtime)
            {
                Lighting::LightContext::SetupPointLight(
                    runtime.graphicsEntityId,
                    {
                        .color = light.color.vec,
                        .intensity = light.intensity,
                        .range = light.range,
                        .stageMask = light.stageMask,
                        .castShadows = light.castShadows
                    }
                );
            }
        )
        .Build();

    Game::ProcessorBuilder(world, "GraphicsManager.ReapplySpotLight"_atm)
        .OnlyModified()
        .Func(
            [](Game::World* world, GraphicsFeature::SpotLight const& light, GraphicsFeature::SpotLightRuntime const& runtime)
            {
                Lighting::LightContext::SetupSpotLight(
                    runtime.graphicsEntityId,
                    {
                        .color = light.color.vec,
                        .intensity = light.intensity,
                        .innerConeAngle = Math::deg2rad(light.innerConeAngle),
                        .outerConeAngle = Math::deg2rad(light.outerConeAngle),
                        .range = light.range,
                        .stageMask = light.stageMask,
                        .castShadows = light.castShadows
                    }
                );
            }
        )
        .Build();

    Game::ProcessorBuilder(world, "GraphicsManager.ReapplyAreaLight"_atm)
        .OnlyModified()
        .Func(
            [](Game::World* world, GraphicsFeature::AreaLight const& light, GraphicsFeature::AreaLightRuntime const& runtime)
            {
                Lighting::LightContext::SetupAreaLight(
                    runtime.graphicsEntityId,
                    {
                        .shape = (Lighting::LightContext::AreaLightShape)light.shape,
                        .color = light.color.vec,
                        .intensity = light.intensity,
                        .range = light.range,
                        .stageMask = light.stageMask,
                        .twoSided = light.twoSided,
                        .castShadows = light.castShadows,
                        .renderMesh = light.renderMesh
                    }
                );
            }
        )
        .Build();

    Game::ProcessorBuilder(world, "GraphicsManager.ReapplyDirectionalLight"_atm)
        .OnlyModified()
        .Func(
            [](Game::World* world, GraphicsFeature::DirectionalLight const& light, GraphicsFeature::DirectionalLightRuntime const& runtime)
            {
                Lighting::LightContext::SetColor(runtime.graphicsEntityId, light.color.vec);
                Lighting::LightContext::SetIntensity(runtime.graphicsEntityId, light.intensity);
            }
        )
        .Build();
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::OnActivate()
{
    Manager::OnActivate();
    this->InitUpdateModelTransformProcessor();
    this->InitUpdateSkeletonBoneProcessor();
    this->InitUpdateParticleTransformProcessor();
    this->InitUpdateLightTransformProcessor();
    this->InitUpdateDecalTransformProcessor();
    this->InitUpdateDDGIVolumeTransformProcessor();
    this->InitUpdateEnvironmentProcessor();
    this->InitCharacterProcessors();
    this->InitLightSettingsProcessors();
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::OnDeactivate()
{
    Manager::OnDeactivate();
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::InitModel(Game::World* world, Game::Entity entity, Model*)
{
    AttachRuntimeComponent(world, entity, Game::GetComponentId<ModelRuntime>());
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::DecayModel(Game::World* world, Game::Entity entity, Model*)
{
    DetachRuntimeComponent(world, entity, Game::GetComponentId<ModelRuntime>());
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::InitModelRuntime(Game::World* world, Game::Entity entity, ModelRuntime* runtime)
{
    ClearRuntimeAttachPending(world, entity, Game::GetComponentId<ModelRuntime>());

    const Model model = world->HasComponent<Model>(entity) ? world->GetComponent<Model>(entity) : Model();

    runtime->graphicsEntityId = Graphics::CreateEntity().id;
    Game::Position pos = world->GetComponent<Game::Position>(entity);
    Game::Orientation orient = world->GetComponent<Game::Orientation>(entity);
    Game::Scale scale = world->GetComponent<Game::Scale>(entity);
    Math::mat4 worldTransform = Math::trs(pos, orient, scale);
    RegisterModelEntity(runtime->graphicsEntityId, model.resource, model.stages.GetBits(0), model.raytracing, worldTransform);
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::DecayModelRuntime(Game::World*, Game::Entity, ModelRuntime* runtime)
{
    DeregisterModelEntity(runtime);
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::InitAnimator(Game::World* world, Game::Entity entity, Animator*)
{
    AttachRuntimeComponent(world, entity, Game::GetComponentId<AnimatorRuntime>());
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::DecayAnimator(Game::World* world, Game::Entity entity, Animator*)
{
    DetachRuntimeComponent(world, entity, Game::GetComponentId<AnimatorRuntime>());
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::InitAnimatorRuntime(Game::World* world, Game::Entity entity, AnimatorRuntime*)
{
    ClearRuntimeAttachPending(world, entity, Game::GetComponentId<AnimatorRuntime>());
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::InitDirectionalLight(Game::World* world, Game::Entity entity, DirectionalLight*)
{
    AttachRuntimeComponent(world, entity, Game::GetComponentId<DirectionalLightRuntime>());
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::DecayDirectionalLight(Game::World* world, Game::Entity entity, DirectionalLight*)
{
    DetachRuntimeComponent(world, entity, Game::GetComponentId<DirectionalLightRuntime>());
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::InitDirectionalLightRuntime(Game::World* world, Game::Entity entity, DirectionalLightRuntime* runtime)
{
    ClearRuntimeAttachPending(world, entity, Game::GetComponentId<DirectionalLightRuntime>());

    const DirectionalLight light = world->HasComponent<DirectionalLight>(entity) ? world->GetComponent<DirectionalLight>(entity) : DirectionalLight();
    const Game::Orientation orient = world->GetComponent<Game::Orientation>(entity);
    const Math::vec3 direction = Math::xyz(Math::rotationquat(orient).z_axis());
    const float azimuth = atan2f(direction.z, direction.x);
    const float zenith = Math::max(Math::acos(Math::clamp(direction.y, -1.0f, 1.0f)), 0.001f);

    runtime->graphicsEntityId = Graphics::CreateEntity().id;
    Lighting::LightContext::RegisterEntity(runtime->graphicsEntityId);
    Lighting::LightContext::SetupDirectionalLight(
        runtime->graphicsEntityId,
        {
            .view = GraphicsFeatureUnit::Instance()->GetDefaultView(),
            .color = light.color.vec,
            .intensity = light.intensity,
            .zenith = zenith,
            .azimuth = azimuth,
            .stageMask = Graphics::PRIMARY_STAGE_MASK,
            .castShadows = true
        }
    );
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::DecayDirectionalLightRuntime(Game::World*, Game::Entity, DirectionalLightRuntime* runtime)
{
    DeregisterLight(runtime->graphicsEntityId);
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::InitPointLight(Game::World* world, Game::Entity entity, PointLight*)
{
    AttachRuntimeComponent(world, entity, Game::GetComponentId<PointLightRuntime>());
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::DecayPointLight(Game::World* world, Game::Entity entity, PointLight*)
{
    DetachRuntimeComponent(world, entity, Game::GetComponentId<PointLightRuntime>());
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::InitPointLightRuntime(Game::World* world, Game::Entity entity, PointLightRuntime* runtime)
{
    ClearRuntimeAttachPending(world, entity, Game::GetComponentId<PointLightRuntime>());

    const PointLight light = world->HasComponent<PointLight>(entity) ? world->GetComponent<PointLight>(entity) : PointLight();
    const Game::Position pos = world->GetComponent<Game::Position>(entity);

    // TODO: Cookie projection support
    runtime->graphicsEntityId = Graphics::CreateEntity().id;
    Lighting::LightContext::RegisterEntity(runtime->graphicsEntityId);
    Lighting::LightContext::SetupPointLight(
        runtime->graphicsEntityId,
        {
            .color = light.color.vec,
            .intensity = light.intensity,
            .range = light.range,
            .stageMask = light.stageMask,
            .castShadows = light.castShadows
        }
    );
    Lighting::LightContext::SetPosition(runtime->graphicsEntityId, pos);
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::DecayPointLightRuntime(Game::World*, Game::Entity, PointLightRuntime* runtime)
{
    DeregisterLight(runtime->graphicsEntityId);
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::InitSpotLight(Game::World* world, Game::Entity entity, SpotLight*)
{
    AttachRuntimeComponent(world, entity, Game::GetComponentId<SpotLightRuntime>());
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::DecaySpotLight(Game::World* world, Game::Entity entity, SpotLight*)
{
    DetachRuntimeComponent(world, entity, Game::GetComponentId<SpotLightRuntime>());
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::InitSpotLightRuntime(Game::World* world, Game::Entity entity, SpotLightRuntime* runtime)
{
    ClearRuntimeAttachPending(world, entity, Game::GetComponentId<SpotLightRuntime>());

    const SpotLight light = world->HasComponent<SpotLight>(entity) ? world->GetComponent<SpotLight>(entity) : SpotLight();
    const Game::Position pos = world->GetComponent<Game::Position>(entity);
    const Game::Orientation rot = world->GetComponent<Game::Orientation>(entity);

    // TODO: Cookie projection support
    runtime->graphicsEntityId = Graphics::CreateEntity().id;
    Lighting::LightContext::RegisterEntity(runtime->graphicsEntityId);
    Lighting::LightContext::SetupSpotLight(
        runtime->graphicsEntityId,
        {
            .color = light.color.vec,
            .intensity = light.intensity,
            .innerConeAngle = Math::deg2rad(light.innerConeAngle),
            .outerConeAngle = Math::deg2rad(light.outerConeAngle),
            .range = light.range,
            .stageMask = light.stageMask,
            .castShadows = light.castShadows
        }
    );
    Lighting::LightContext::SetPosition(runtime->graphicsEntityId, pos);
    Lighting::LightContext::SetRotation(runtime->graphicsEntityId, rot);
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::DecaySpotLightRuntime(Game::World*, Game::Entity, SpotLightRuntime* runtime)
{
    DeregisterLight(runtime->graphicsEntityId);
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::InitAreaLight(Game::World* world, Game::Entity entity, AreaLight*)
{
    AttachRuntimeComponent(world, entity, Game::GetComponentId<AreaLightRuntime>());
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::DecayAreaLight(Game::World* world, Game::Entity entity, AreaLight*)
{
    DetachRuntimeComponent(world, entity, Game::GetComponentId<AreaLightRuntime>());
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::InitAreaLightRuntime(Game::World* world, Game::Entity entity, AreaLightRuntime* runtime)
{
    ClearRuntimeAttachPending(world, entity, Game::GetComponentId<AreaLightRuntime>());

    const AreaLight light = world->HasComponent<AreaLight>(entity) ? world->GetComponent<AreaLight>(entity) : AreaLight();
    const Game::Position pos = world->GetComponent<Game::Position>(entity);
    const Game::Orientation rot = world->GetComponent<Game::Orientation>(entity);
    const Game::Scale scale = world->GetComponent<Game::Scale>(entity);

    runtime->graphicsEntityId = Graphics::CreateEntity().id;
    Lighting::LightContext::RegisterEntity(runtime->graphicsEntityId);
    Lighting::LightContext::SetupAreaLight(
        runtime->graphicsEntityId,
        {
            .shape = (Lighting::LightContext::AreaLightShape)light.shape,
            .color = light.color.vec,
            .intensity = light.intensity,
            .range = light.range,
            .stageMask = light.stageMask,
            .twoSided = light.twoSided,
            .castShadows = light.castShadows,
            .renderMesh = light.renderMesh
        }
    );
    Lighting::LightContext::SetPosition(runtime->graphicsEntityId, pos);
    Lighting::LightContext::SetRotation(runtime->graphicsEntityId, rot);
    Lighting::LightContext::SetScale(runtime->graphicsEntityId, scale);
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::DecayAreaLightRuntime(Game::World*, Game::Entity, AreaLightRuntime* runtime)
{
    DeregisterLight(runtime->graphicsEntityId);
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::InitDecal(Game::World* world, Game::Entity entity, Decal* decal)
{
    decal->graphicsEntityId = Graphics::InvalidGraphicsEntityId.id;
    if (!decal->albedo.IsValid())
    {
        return;
    }
    const Graphics::GraphicsEntityId gfxId = Graphics::CreateEntity();
    decal->graphicsEntityId = gfxId.id;
    Game::Position pos = world->GetComponent<Game::Position>(entity);
    Game::Orientation rot = world->GetComponent<Game::Orientation>(entity);
    Game::Scale scale = world->GetComponent<Game::Scale>(entity);
    Decals::DecalContext::RegisterEntity(gfxId);
    Decals::DecalContext::SetupDecalPBR(
        gfxId,
        Math::trs(pos, rot, scale),
        Resources::InvalidResourceId,
        Resources::InvalidResourceId,
        Resources::InvalidResourceId,
        decal->albedoColor
    );

    // a texture is handed to the decal once it has loaded, an optional one that is not set leaves the surface's
    using Setter = void (*)(const Graphics::GraphicsEntityId, const Resources::ResourceId);
    auto load = [gfxId](const Resources::ResourceName& name, Setter set)
    {
        if (!name.IsValid())
        {
            return;
        }
        Resources::CreateResource(IO::Path::Parse(name.Value()), "decal",
            [gfxId, set](Resources::ResourceId rid)
            {
                if (!Graphics::GraphicsServer::Instance()->IsValidGraphicsEntity(gfxId) || !Decals::DecalContext::IsEntityRegistered(gfxId))
                {
                    Resources::DiscardResource(rid);
                    return;
                }
                CoreGraphics::TextureIdLock _0(rid);
                set(gfxId, rid);
            },
            nullptr);
    };
    load(decal->albedo, &Decals::DecalContext::SetAlbedoTexture);
    load(decal->normal, &Decals::DecalContext::SetNormalTexture);
    load(decal->material, &Decals::DecalContext::SetMaterialTexture);
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsManager::InitDDGIVolume(Game::World* world, Game::Entity entity, DDGIVolume* volume)
{
    // scenes can hold an id from when they were saved, it must not be taken for one of this run when the volume goes
    volume->graphicsEntityId = Graphics::InvalidGraphicsEntityId.id;
    if (!CoreGraphics::RayTracingSupported)
    {
        return;
    }
    volume->graphicsEntityId = Graphics::CreateEntity().id;
    GI::DDGIContext::RegisterEntity(volume->graphicsEntityId);
    GI::DDGIContext::VolumeSetup setup;
    setup.numProbesX = volume->numProbesX;
    setup.numProbesY = volume->numProbesY;
    setup.numProbesZ = volume->numProbesZ;
    setup.numRaysPerProbe = volume->numRaysPerProbe;
    setup.position = world->GetComponent<Game::Position>(entity);
    setup.size = world->GetComponent<Game::Scale>(entity);
    setup.irradianceScale = volume->irradianceScale;
    setup.normalBias = volume->normalBias;
    setup.viewBias = volume->viewBias;
    setup.distanceExponent = volume->distanceExponent;
    setup.hysteresis = volume->hysteresis;
    setup.blend = volume->borderBlend;
    setup.blendCutoff = volume->borderBlendCutoff;
    setup.updateBudget = volume->updateBudget;

    setup.options.flags.relocate = volume->relocate;
    setup.options.flags.scrolling = volume->scrolling;
    setup.options.flags.classify = volume->classify;

    GI::DDGIContext::SetupVolume(volume->graphicsEntityId, setup);
}

//------------------------------------------------------------------------------
/**
    The renderer has one sun, sky and fog. The newest Environment sets them
*/
void
GraphicsManager::InitEnvironment(Game::World* world, Game::Entity entity, Environment* environment)
{
    const Graphics::GraphicsEntityId sun = GraphicsFeatureUnit::Instance()->globalLight;
    if (environmentState.active == 0)
    {
        environmentState.sunDirection = Lighting::LightContext::GetPosition(sun);
        environmentState.sunColor = Lighting::LightContext::GetColor(sun);
        environmentState.sunIntensity = Lighting::LightContext::GetIntensity(sun);
        environmentState.viewportLightIntensity = SetViewportLightIntensity(0.0f);
        environmentState.skyLight = Graphics::EnvironmentContext::GetSkyLight();
        environmentState.exposure = Graphics::EnvironmentContext::GetExposure();
        environmentState.filmicToneMapping = Graphics::EnvironmentContext::GetFilmicToneMapping();
        environmentState.toneMapping = Graphics::EnvironmentContext::GetToneMapping();
        environmentState.outline = Graphics::EnvironmentContext::GetOutline();
        environmentState.distanceFog = Graphics::EnvironmentContext::GetDistanceFog();
        environmentState.fogColor = Fog::VolumetricFogContext::GetGlobalFogAbsorption();
        environmentState.fogTurbidity = Fog::VolumetricFogContext::GetGlobalFogTurbidity();
        environmentState.heightFog = Fog::VolumetricFogContext::GetGlobalHeightFog();
    }
    environment->handle = ++environmentState.counter;
    environmentState.active = environment->handle;

    SetSunOrientation(world->GetComponent<Game::Orientation>(entity));
    Lighting::LightContext::SetColor(sun, environment->sunColor.vec);
    Lighting::LightContext::SetIntensity(sun, environment->sunIntensity);
    const Math::vec3 skyColor = environment->skyColor.vec;
    Graphics::EnvironmentContext::SetSkyLight(skyColor * environment->skyIntensity);
    SetSkyTexture(environment->skyTexture);
    Graphics::EnvironmentContext::SetExposure(Math::max(environment->exposure, 0.0f));
    Graphics::EnvironmentContext::SetFilmicToneMapping(environment->filmicToneMapping);
    Graphics::EnvironmentContext::SetToneMapping(environment->toneMapping);
    Graphics::EnvironmentContext::SetOutline({
        .color = environment->outlineColor.vec,
        .width = environment->outlineWidth,
        .depthStart = environment->outlineDepthStart,
        .depthFull = environment->outlineDepthFull
    });
    Graphics::EnvironmentContext::SetDistanceFog({
        .mode = (Graphics::EnvironmentContext::FogMode)Math::clamp(environment->distanceFog, 0, 3),
        .color = environment->distanceFogColor.vec,
        .start = environment->distanceFogStart,
        .end = environment->distanceFogEnd,
        .density = environment->distanceFogDensity
    });
    Fog::VolumetricFogContext::SetGlobalFogAbsorption(environment->fogColor.vec);
    Fog::VolumetricFogContext::SetGlobalFogTurbidity(0.0f);
    Fog::VolumetricFogContext::SetGlobalHeightFog({
        .density = environment->fogDensity,
        .height = environment->fogHeight,
        .heightFalloff = environment->fogHeightFalloff,
        .start = environment->fogStart,
        .maxOpacity = environment->fogMaxOpacity
    });
}

//------------------------------------------------------------------------------
/**
    A terrain without a file, or whose file isn't exported yet, is the flat default one, so a new
    Terrain component shows something to edit
*/
void
GraphicsManager::InitTerrain(Game::World* world, Game::Entity entity, Terrain* terrain)
{
    terrain->graphicsEntityId = Graphics::CreateEntity().id;
    ::Terrain::TerrainContext::RegisterEntity(terrain->graphicsEntityId);
    ::Terrain::TerrainCreateInfo createInfo;

    Render::TerrainResourceT resource;
    if (!ReadTerrainFile(terrain->resource, resource))
    {
        if (terrain->resource.IsValid())
            n_warning("Terrain: '%s' could not be read, the terrain is flat\n", terrain->resource.Value());
        DefaultTerrainResource(resource);
    }

    createInfo.minHeight = resource.min_height;
    createInfo.maxHeight = resource.max_height;
    createInfo.quadsPerTileX = resource.quads_per_tile_x;
    createInfo.quadsPerTileY = resource.quads_per_tile_z;
    createInfo.tileWidth = resource.tile_width;
    createInfo.tileHeight = resource.tile_height;
    createInfo.width = resource.world_size_x;
    createInfo.height = resource.world_size_z;
    createInfo.heightMap = TerrainTexture(resource.height_map, "system:black:tex");
    createInfo.decisionMap = TerrainTexture(resource.decision_map, "system:white:tex");
    createInfo.enableRayTracing = resource.enable_ray_tracing;
    ::Terrain::TerrainContext::SetupTerrain(terrain->graphicsEntityId, createInfo);

    for (auto const& biome : resource.biomes)
    {
        ::Terrain::BiomeSettings settings;
        settings.biomeMask = TerrainTexture(biome->mask, "system:white:tex");
        for (uint i = 0; i < 4 && i < biome->materials.size(); i++)
        {
            settings.materials[i].albedo = TerrainTexture(biome->materials[i]->albedo, "system:white:tex");
            settings.materials[i].material = TerrainTexture(biome->materials[i]->material, "system:default_material:tex");
            settings.materials[i].normal = TerrainTexture(biome->materials[i]->normals, "system:nobump:tex");
        }
        settings.biomeParameters.heightThreshold = biome->height_threshold;
        settings.biomeParameters.slopeThreshold = biome->slope_threshold;
        settings.biomeParameters.uvScaleFactor = biome->uv_scale_factor;
        ::Terrain::TerrainContext::CreateBiome(terrain->graphicsEntityId, settings);
    }

    Vegetation::VegetationContext::RegisterEntity(terrain->graphicsEntityId);
    Vegetation::VegetationContext::Setup(terrain->graphicsEntityId);
    for (auto const& vegetation : resource.vegetation)
    {
        Vegetation::VegetationMeshSetup mesh;
        mesh.mask = TerrainTexture(vegetation->mask, "system:black:tex");
        mesh.model = TerrainModel(vegetation->model, "system:box:mdl");
        mesh.heightThreshold = vegetation->height_threshold;
        mesh.slopeThreshold = vegetation->slope_threshold;
        mesh.density = vegetation->density;
        mesh.minScale = vegetation->min_scale;
        mesh.maxScale = vegetation->max_scale;
        mesh.normalAlignment = vegetation->normal_alignment;
        Vegetation::VegetationContext::SetupMesh(terrain->graphicsEntityId, mesh);
    }
}

//------------------------------------------------------------------------------
/**
    An entity without an effect named stays without a graphics entity, so a particle component
    can be added before its effect is picked
*/
void
GraphicsManager::InitParticle(Game::World* world, Game::Entity entity, Particle* particle)
{
    particle->graphicsEntityId = Graphics::InvalidGraphicsEntityId.id;
    if (!particle->resource.IsValid())
    {
        return;
    }
    particle->graphicsEntityId = Graphics::CreateEntity().id;
    Game::Position pos = world->GetComponent<Game::Position>(entity);
    Game::Orientation orient = world->GetComponent<Game::Orientation>(entity);
    Game::Scale scale = world->GetComponent<Game::Scale>(entity);
    Math::mat4 worldTransform = Math::trs(pos, orient, scale);

    Particles::ParticleContext::RegisterEntity(particle->graphicsEntityId);
    Particles::ParticleContext::Setup(particle->graphicsEntityId, IO::Path::Parse(particle->resource.Value()), particle->stages.GetBits(0), worldTransform);
    if (particle->autoplay)
    {
        Particles::ParticleContext::Play(particle->graphicsEntityId, Particles::ParticleContext::RestartIfPlaying);
    }
}

//------------------------------------------------------------------------------
/**
    Cleanup all graphics entities. A world that is cleaned up never runs its decay buffers, so the
    render state of every component that made one is taken back here. What a runtime component
    made, that component gives back
*/
void
GraphicsManager::OnCleanup(Game::World* world)
{
    { // Model cleanup, the render state made by the runtime component
        Game::Filter filter = Game::FilterBuilder().Including<ModelRuntime>().Build();
        Game::Dataset data = world->Query(filter);

        for (int v = 0; v < data.numViews; v++)
        {
            Game::Dataset::View const& view = data.views[v];
            ModelRuntime const* const componentData = (ModelRuntime*)view.buffers[0];

            for (IndexT i = 0; i < view.numInstances; ++i)
            {
                DeregisterModelEntity(componentData + i);
            }
        }

        Game::DestroyFilter(filter);
    }
    { // Pointlight cleanup
        Game::Filter filter = Game::FilterBuilder().Including<PointLightRuntime>().Build();
        Game::Dataset data = world->Query(filter);

        for (int v = 0; v < data.numViews; v++)
        {
            Game::Dataset::View const& view = data.views[v];
            PointLightRuntime const* const componentData = (PointLightRuntime*)view.buffers[0];

            for (IndexT i = 0; i < view.numInstances; ++i)
                DeregisterLight((componentData + i)->graphicsEntityId);
        }

        Game::DestroyFilter(filter);
    }
    { // Spotlight cleanup
        Game::Filter filter = Game::FilterBuilder().Including<SpotLightRuntime>().Build();
        Game::Dataset data = world->Query(filter);

        for (int v = 0; v < data.numViews; v++)
        {
            Game::Dataset::View const& view = data.views[v];
            SpotLightRuntime const* const componentData = (SpotLightRuntime*)view.buffers[0];

            for (IndexT i = 0; i < view.numInstances; ++i)
                DeregisterLight((componentData + i)->graphicsEntityId);
        }

        Game::DestroyFilter(filter);
    }
    { // AreaLight cleanup
        Game::Filter filter = Game::FilterBuilder().Including<AreaLightRuntime>().Build();
        Game::Dataset data = world->Query(filter);

        for (int v = 0; v < data.numViews; v++)
        {
            Game::Dataset::View const& view = data.views[v];
            AreaLightRuntime const* const componentData = (AreaLightRuntime*)view.buffers[0];

            for (IndexT i = 0; i < view.numInstances; ++i)
                DeregisterLight((componentData + i)->graphicsEntityId);
        }

        Game::DestroyFilter(filter);
    }
    { // DirectionalLight cleanup
        Game::Filter filter = Game::FilterBuilder().Including<DirectionalLightRuntime>().Build();
        Game::Dataset data = world->Query(filter);

        for (int v = 0; v < data.numViews; v++)
        {
            Game::Dataset::View const& view = data.views[v];
            DirectionalLightRuntime const* const componentData = (DirectionalLightRuntime*)view.buffers[0];

            for (IndexT i = 0; i < view.numInstances; ++i)
                DeregisterLight((componentData + i)->graphicsEntityId);
        }

        Game::DestroyFilter(filter);
    }
    { // Particle cleanup
        Game::Filter filter = Game::FilterBuilder().Including<Particle>().Build();
        Game::Dataset data = world->Query(filter);

        for (int v = 0; v < data.numViews; v++)
        {
            Game::Dataset::View const& view = data.views[v];
            Particle const* const componentData = (Particle*)view.buffers[0];

            for (IndexT i = 0; i < view.numInstances; ++i)
            {
                DeregisterParticleEntity(componentData + i);
            }
        }

        Game::DestroyFilter(filter);
    }
    { // Decal cleanup
        Game::Filter filter = Game::FilterBuilder().Including<Decal>().Build();
        Game::Dataset data = world->Query(filter);

        for (int v = 0; v < data.numViews; v++)
        {
            Game::Dataset::View const& view = data.views[v];
            Decal const* const componentData = (Decal*)view.buffers[0];

            for (IndexT i = 0; i < view.numInstances; ++i)
            {
                DeregisterDecal((componentData + i)->graphicsEntityId);
            }
        }

        Game::DestroyFilter(filter);
    }
    { // DDGIVolume cleanup
        Game::Filter filter = Game::FilterBuilder().Including<DDGIVolume>().Build();
        Game::Dataset data = world->Query(filter);

        for (int v = 0; v < data.numViews; v++)
        {
            Game::Dataset::View const& view = data.views[v];
            DDGIVolume const* const componentData = (DDGIVolume*)view.buffers[0];

            for (IndexT i = 0; i < view.numInstances; ++i)
            {
                DeregisterDDGIVolume((componentData + i)->graphicsEntityId);
            }
        }

        Game::DestroyFilter(filter);
    }
    { // Terrain cleanup
        Game::Filter filter = Game::FilterBuilder().Including<Terrain>().Build();
        Game::Dataset data = world->Query(filter);

        for (int v = 0; v < data.numViews; v++)
        {
            Game::Dataset::View const& view = data.views[v];
            Terrain const* const componentData = (Terrain*)view.buffers[0];

            for (IndexT i = 0; i < view.numInstances; ++i)
                DeregisterTerrain((componentData + i)->graphicsEntityId);
        }

        Game::DestroyFilter(filter);
    }
    { // Environment cleanup
        Game::Filter filter = Game::FilterBuilder().Including<Environment>().Build();
        Game::Dataset data = world->Query(filter);

        for (int v = 0; v < data.numViews; v++)
        {
            Game::Dataset::View const& view = data.views[v];
            Environment const* const componentData = (Environment*)view.buffers[0];

            for (IndexT i = 0; i < view.numInstances; ++i)
            {
                DeregisterEnvironment(componentData + i);
            }
        }

        Game::DestroyFilter(filter);
    }
}

} // namespace GraphicsFeature

//------------------------------------------------------------------------------
/**
*/
template <>
void
Game::ComponentDrawFuncT<GraphicsFeature::AreaLightShape>(Game::Entity, Game::ComponentId component, void* data, bool* commit)
{
    ImGui::PushID(component.id + 0x125233 + reinterpret_cast<intptr_t>(data));
    static const char* items[] {"Disk", "Rectangle", "Tube"};
    static_assert(sizeof(items) / sizeof(const char*) == (int)GraphicsFeature::AreaLightShape::NumAreaLightShape);
    GraphicsFeature::AreaLightShape* selectedItem = (GraphicsFeature::AreaLightShape*)data;
    if (ImGui::Combo("##AreaShape", (int*)selectedItem, items, IM_ARRAYSIZE(items)))
    {
        *commit = true;
    }
    ImGui::PopID();
}
