#pragma once
//------------------------------------------------------------------------------
/**
    @class  GraphicsFeature::GraphicsManager

    Handles logic for connecting the game layer with the render layer.

    @copyright
    (C) 2020-2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "core/refcounted.h"
#include "core/singleton.h"
#include "game/manager.h"
#include "game/category.h"
#include "graphics/graphicsentity.h"
#include "components/camera.h"
#include "components/decal.h"
#include "components/environment.h"
#include "components/lighting.h"
#include "components/model.h"
#include "components/particle.h"
#include "components/gi.h"
#include "components/terrain.h"

namespace GraphicsFeature
{

class GraphicsManager : public Game::Manager
{
    __DeclareClass(GraphicsManager)
public:

    GraphicsManager();
    virtual ~GraphicsManager();

    void OnActivate() override;
    void OnDeactivate() override;
    void OnDecay() override;
    void OnCleanup(Game::World* world) override;

    static void InitModel(Game::World* world, Game::Entity entity, Model* model);
    static void DecayModel(Game::World* world, Game::Entity entity, Model* model);
    static void InitModelRuntime(Game::World* world, Game::Entity entity, ModelRuntime* runtime);
    static void DecayModelRuntime(Game::World* world, Game::Entity entity, ModelRuntime* runtime);
    static void InitAnimator(Game::World* world, Game::Entity entity, Animator* animator);
    static void DecayAnimator(Game::World* world, Game::Entity entity, Animator* animator);
    static void InitAnimatorRuntime(Game::World* world, Game::Entity entity, AnimatorRuntime* runtime);
    static void InitDirectionalLight(Game::World* world, Game::Entity entity, DirectionalLight* light);
    static void DecayDirectionalLight(Game::World* world, Game::Entity entity, DirectionalLight* light);
    static void InitDirectionalLightRuntime(Game::World* world, Game::Entity entity, DirectionalLightRuntime* runtime);
    static void DecayDirectionalLightRuntime(Game::World* world, Game::Entity entity, DirectionalLightRuntime* runtime);
    static void InitPointLight(Game::World* world, Game::Entity entity, PointLight* light);
    static void DecayPointLight(Game::World* world, Game::Entity entity, PointLight* light);
    static void InitPointLightRuntime(Game::World* world, Game::Entity entity, PointLightRuntime* runtime);
    static void DecayPointLightRuntime(Game::World* world, Game::Entity entity, PointLightRuntime* runtime);
    static void InitSpotLight(Game::World* world, Game::Entity entity, SpotLight* light);
    static void DecaySpotLight(Game::World* world, Game::Entity entity, SpotLight* light);
    static void InitSpotLightRuntime(Game::World* world, Game::Entity entity, SpotLightRuntime* runtime);
    static void DecaySpotLightRuntime(Game::World* world, Game::Entity entity, SpotLightRuntime* runtime);
    static void InitAreaLight(Game::World* world, Game::Entity entity, AreaLight* light);
    static void DecayAreaLight(Game::World* world, Game::Entity entity, AreaLight* light);
    static void InitAreaLightRuntime(Game::World* world, Game::Entity entity, AreaLightRuntime* runtime);
    static void DecayAreaLightRuntime(Game::World* world, Game::Entity entity, AreaLightRuntime* runtime);
    /// called automatically when a particle effect needs to be initialized
    static void InitParticle(Game::World* world, Game::Entity entity, Particle* particle);
    /// called automatically when a decal needs to be initialized
    static void InitDecal(Game::World* world, Game::Entity entity, Decal* decal);
    /// called automatically when a ddgi volume needs to be initialized
    static void InitDDGIVolume(Game::World* world, Game::Entity entity, DDGIVolume* volume);
    /// Called automatically when a terrain needs to be initialized
    static void InitTerrain(Game::World* world, Game::Entity entity, Terrain* terrain);
    /// Called automatically when an environment needs to be initialized
    static void InitEnvironment(Game::World* world, Game::Entity entity, Environment* environment);
    /// called automatically when a skeleton bone is removed, its joint goes back to the character's clips
    static void DecaySkeletonBone(Game::World* world, Game::Entity entity, SkeletonBone* bone);

private:
    void InitUpdateModelTransformProcessor();
    void InitUpdateSkeletonBoneProcessor();
    void InitUpdateParticleTransformProcessor();
    void InitUpdateLightTransformProcessor();
    void InitUpdateDecalTransformProcessor();
    void InitUpdateDDGIVolumeTransformProcessor();
    void InitUpdateEnvironmentProcessor();
    void InitCharacterProcessors();
    void InitLightSettingsProcessors();
};

} // namespace GraphicsFeature

namespace Game
{
template <>
void ComponentDrawFuncT<GraphicsFeature::AreaLightShape>(Game::Entity, ComponentId, void*, bool*);
}
