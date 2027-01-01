//------------------------------------------------------------------------------
//  graphicsfeature/graphicsfeatureunit.cc
//  (C) 2018-2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "application/stdneb.h"
#include "graphicsfeature/graphicsfeatureunit.h"
#include "graphicsfeature/runtimeattach.h"
#include "graphicsfeature/terrain/terrainfile.h"
#include "lighting/lightcontext.h"
#include "models/modelcontext.h"
#include "graphics/cameracontext.h"
#include "visibility/visibilitycontext.h"
#include "dynui/imguicontext.h"
#if WITH_NEBULA_ADDON_TBUI
#include "tbui/tbuicontext.h"
#endif
#if WITH_NEBULA_ADDON_RMLUI
#include "rmlui/rmluicontext.h"
#endif
#include "characters/charactercontext.h"
#include "dynui/im3d/im3dcontext.h"
#include "appgame/gameapplication.h"
#include "graphics/environmentcontext.h"
#include "clustering/clustercontext.h"
#include "fog/volumetricfogcontext.h"
#include "posteffects/bloomcontext.h"
#include "posteffects/dofcontext.h"
#include "posteffects/ssaocontext.h"
#include "decals/decalcontext.h"
#include "debug/framescriptinspector.h"
#if WITH_NEBULA_EDITOR
#include "coregraphics/graphicsdevice.h"
#include "graphicsfeature/editor/graphicseditor.h"
#include "graphicsfeature/editor/framebenchmark.h"
#include "io/stream.h"
#include "neweditor/api/editorfeature.h"
#endif
#include "terrain/terraincontext.h"
#include "vegetation/vegetationcontext.h"
#include "posteffects/histogramcontext.h"
#include "posteffects/downsamplingcontext.h"
#include "particles/particlecontext.h"
#include "raytracing/raytracingcontext.h"

#include "graphics/globalconstants.h"

#include "graphicsfeature/managers/graphicsmanager.h"
#include "graphicsfeature/managers/cameramanager.h"

#include "nflatbuffer/nebula_flat.h"
#include "nflatbuffer/flatbufferinterface.h"
#include "flat/options/levelsettings.h"
#include "components/camera.h"
#include "components/decal.h"
#include "components/lighting.h"
#include "components/model.h"
#include "components/particle.h"
#include "components/terrain.h"

#include "terrain/terraincontext.h"

#include "frame/default.h"
#include "frame/shadows.h"
#include "gi/ddgicontext.h"

using namespace Graphics;
using namespace Visibility;
using namespace Models;
using namespace Particles;

namespace GraphicsFeature
{
__ImplementClass(GraphicsFeature::GraphicsFeatureUnit, 'FXFU', Game::FeatureUnit);
__ImplementSingleton(GraphicsFeatureUnit);

//------------------------------------------------------------------------------
/**
*/
GraphicsFeatureUnit::GraphicsFeatureUnit() :
    defaultFrameScript("frame:vkdefault.json"_uri)
    , defaultView(Graphics::InvalidViewId)
    , mainWindow(CoreGraphics::InvalidWindowId)
    , windowless(false)
{
    __ConstructSingleton;
    title = App::Application::Instance()->GetAppTitle().AsCharPtr();
}

//------------------------------------------------------------------------------
/**
*/
GraphicsFeatureUnit::~GraphicsFeatureUnit()
{
    __DestructSingleton;
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsFeatureUnit::OnAttach()
{
    // a Terrain names its file as folder:file:ter
    RegisterTerrainPathMappings();

    this->RegisterComponentType<PointLight>({ .decay = true, .OnInit = &GraphicsManager::InitPointLight, .OnDecay = &GraphicsManager::DecayPointLight });
    this->RegisterComponentType<PointLightRuntime>({ .decay = true, .runtime = true, .OnInit = &GraphicsManager::InitPointLightRuntime, .OnDecay = &GraphicsManager::DecayPointLightRuntime });
    this->RegisterComponentType<SpotLight>({ .decay = true, .OnInit = &GraphicsManager::InitSpotLight, .OnDecay = &GraphicsManager::DecaySpotLight });
    this->RegisterComponentType<SpotLightRuntime>({ .decay = true, .runtime = true, .OnInit = &GraphicsManager::InitSpotLightRuntime, .OnDecay = &GraphicsManager::DecaySpotLightRuntime });
    this->RegisterComponentType<AreaLight>({ .decay = true, .OnInit = &GraphicsManager::InitAreaLight, .OnDecay = &GraphicsManager::DecayAreaLight });
    this->RegisterComponentType<AreaLightRuntime>({ .decay = true, .runtime = true, .OnInit = &GraphicsManager::InitAreaLightRuntime, .OnDecay = &GraphicsManager::DecayAreaLightRuntime });
    this->RegisterComponentType<DirectionalLight>({ .decay = true, .OnInit = &GraphicsManager::InitDirectionalLight, .OnDecay = &GraphicsManager::DecayDirectionalLight });
    this->RegisterComponentType<DirectionalLightRuntime>({ .decay = true, .runtime = true, .OnInit = &GraphicsManager::InitDirectionalLightRuntime, .OnDecay = &GraphicsManager::DecayDirectionalLightRuntime });
    this->RegisterComponentType<Model>({ .decay = true, .OnInit = &GraphicsManager::InitModel, .OnDecay = &GraphicsManager::DecayModel });
    this->RegisterComponentType<ModelRuntime>({ .decay = true, .runtime = true, .OnInit = &GraphicsManager::InitModelRuntime, .OnDecay = &GraphicsManager::DecayModelRuntime });
    this->RegisterComponentType<Skeleton>();
    this->RegisterComponentType<Animator>({ .decay = true, .OnInit = &GraphicsManager::InitAnimator, .OnDecay = &GraphicsManager::DecayAnimator });
    this->RegisterComponentType<AnimatorRuntime>({ .decay = true, .runtime = true, .OnInit = &GraphicsManager::InitAnimatorRuntime });
    this->RegisterComponentType<Particle>({ .decay = true, .OnInit = &GraphicsManager::InitParticle });
    this->RegisterComponentType<Decal>({ .decay = true, .OnInit = &GraphicsManager::InitDecal });
    this->RegisterComponentType<DDGIVolume>({ .decay = true, .OnInit = &GraphicsManager::InitDDGIVolume });
    this->RegisterComponentType<SkeletonBone>({.OnDecay = &GraphicsManager::DecaySkeletonBone });
    this->RegisterComponentType<Terrain>({ .decay = true, .OnInit = &GraphicsManager::InitTerrain });
    this->RegisterComponentType<Environment>({ .decay = true, .OnInit = &GraphicsManager::InitEnvironment });
    this->RegisterComponentType<Camera>();

#if WITH_NEBULA_EDITOR
    // the editor keeps runtime components out of the add-component list and the inspector
    Editor::EditorFeatureRegistry::RegisterRuntimeComponents({
        Game::GetComponentId<ModelRuntime>(),
        Game::GetComponentId<AnimatorRuntime>(),
        Game::GetComponentId<PointLightRuntime>(),
        Game::GetComponentId<SpotLightRuntime>(),
        Game::GetComponentId<AreaLightRuntime>(),
        Game::GetComponentId<DirectionalLightRuntime>() });
    RegisterEditorContributions();
    Editor::EditorFeatureRegistry::SetScreenshotCapture(
        Editor::ScreenshotCapture::FromMethod<GraphicsFeatureUnit, &GraphicsFeatureUnit::RequestScreenshotResponse>(this), this);
#endif
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsFeatureUnit::OnActivate()
{
    FeatureUnit::OnActivate();

    this->r_debug = Core::CVarCreate(Core::CVar_Int, "r_debug", "0", "Enable debugging rendering [0,2]");
    this->r_show_frame_inspector = Core::CVarCreate(Core::CVar_Int, "r_show_frame_inspector", "0", "Show the frame script inspector [0,1]");

    this->gfxServer = Graphics::GraphicsServer::Create();
    this->inputServer = Input::InputServer::Create();
    this->gfxServer->Open();
    this->inputServer->Open();
    Util::String contents;

    const IO::URI levelSetupPath("tbl:app/base_level.nlst");
    App::LevelSettingsT levelSettings;
    if (IO::ReadFile(levelSetupPath, contents))
    {
        Flat::FlatbufferInterface::DeserializeFlatbuffer<App::LevelSettings>(levelSettings, (byte*)contents.AsCharPtr());
    }
    auto& terrainSettings = levelSettings.terrain_setup;
    auto& vegetationSettings = levelSettings.vegetation_setup;

    SizeT width = this->GetCmdLineArgs().GetInt("-w", 1280);
    SizeT height = this->GetCmdLineArgs().GetInt("-h", 1024);
    // the window's corner on screen, given by -x and -y. Without them the window is put
    // in the middle of the primary monitor, which is where an author expects to find it
    const int xpos = this->GetCmdLineArgs().GetInt("-x", -1);
    const int ypos = this->GetCmdLineArgs().GetInt("-y", -1);

    //FIXME
    CoreGraphics::WindowCreateInfo wndInfo =
    {
        CoreGraphics::DisplayMode {xpos, ypos, width, height},
        this->title,
        "icon.png",
        CoreGraphics::AntiAliasQuality::None,
        nullptr,
        true,
        true,
        false,
        true
    };
    // A windowless run never draws: no window, and no main view to draw through either. The
    // graphics contexts and component registrations all come up, which is what a process that
    // only reads and writes scene files needs from this feature
    if (!this->windowless)
    {
        this->mainWindow = CreateMainWindow(wndInfo);
        Graphics::GraphicsServer::Instance()->AddWindow(this->mainWindow);
    }

    CoreGraphics::DisplayMode mode = this->windowless ? CoreGraphics::DisplayMode{ 0, 0, width, height }
                                                      : CoreGraphics::WindowGetDisplayMode(this->mainWindow);

    FrameScript_shadows::Initialize(1024, 1024);
    FrameScript_default::Initialize(mode.GetWidth(), mode.GetHeight());
    if (!this->windowless)
    {
        this->defaultView = gfxServer->CreateView("mainview", FrameScript_default::Run, Math::rectangle<int>(0, 0, mode.GetWidth(), mode.GetHeight()), 1u, [](IndexT frameIndex, IndexT bufferIndex) {
            static auto lastFrameSubmission = FrameScript_default::Submission_Scene;
            FrameScript_shadows::Run(Math::rectangle<int>(0, 0, 1024, 1024), frameIndex, bufferIndex);
            FrameScript_default::Bind_Shadows(FrameScript_shadows::Submission_Shadows);
        });
    }
    this->globalLight = Graphics::CreateEntity();

    Im3d::Im3dContext::Create();
    Dynui::ImguiContext::Create();
    //StaticUI::StaticUIContext::Create();
#if WITH_NEBULA_ADDON_TBUI
    TBUI::TBUIContext::Create();
#endif
#if WITH_NEBULA_ADDON_RMLUI
    RmlUi::RmlUiContext::Create();
#endif

    CameraContext::Create();
    ModelContext::Create();
    ObserverContext::Create();
    ObservableContext::Create();
    ParticleContext::Create();

    Raytracing::RaytracingSetupSettings raytracingSettings =
    {
        .maxNumAllowedInstances = 0xFFFF,
    };
    Raytracing::RaytracingContext::Create(raytracingSettings);
    Clustering::ClusterContext::Create(0.01f, 1000.0f, this->mainWindow);

    Lighting::LightContext::Create();
    Decals::DecalContext::Create();
    Characters::CharacterContext::Create();
    Fog::VolumetricFogContext::Create();
    GI::DDGIContext::Create();
    ::Terrain::TerrainContext::Create();
    Vegetation::VegetationContext::Create();
    PostEffects::BloomContext::Create();
    PostEffects::DofContext::Create();
    PostEffects::SSAOContext::Create();
    PostEffects::HistogramContext::Create();
    PostEffects::DownsamplingContext::Create();

    PostEffects::BloomContext::Setup();
    PostEffects::DofContext::Setup();
    PostEffects::SSAOContext::Setup();
    PostEffects::HistogramContext::Setup();
    PostEffects::HistogramContext::SetWindow({ 0.0f, 0.0f }, { 1.0f, 1.0f }, 1);
    PostEffects::DownsamplingContext::Setup();

    Graphics::SetupBufferConstants();
    this->gfxServer->SetResizeCall([](const SizeT windowWidth, const SizeT windowHeight) {
        Graphics::SetupBufferConstants();
    });

    Lighting::LightContext::RegisterEntity(this->globalLight);
    Lighting::LightContext::SetupDirectionalLight(
        this->globalLight,
        {
            .view = this->defaultView,
            .color = Math::vec3(1),
            .intensity = 1000.000f,
            .zenith = (float)70.0_rad,
            .azimuth = (float)0_rad,
            .stageMask = Graphics::PRIMARY_STAGE_MASK,
            .castShadows = true
        }
    );

    ObserverContext::CreateBruteforceSystem({});

    // create environment context for the atmosphere effects
    EnvironmentContext::Create(this->globalLight);

    Util::Array<Graphics::ViewIndependentCall> preLogicCalls =
    {
        Dynui::ImguiContext::NewFrame,
#if WITH_NEBULA_ADDON_TBUI
        TBUI::TBUIContext::FrameUpdate,
#endif
#if WITH_NEBULA_ADDON_RMLUI
        RmlUi::RmlUiContext::FrameUpdate,
#endif
        CameraContext::UpdateCameras,
        // swaps in effects the editor changed, which makes their models again, so it goes before the model jobs
        Particles::ParticleContext::ApplyChanges,
        ModelContext::UpdateTransforms,
        Characters::CharacterContext::UpdateAnimations,
        Fog::VolumetricFogContext::RenderUI,
        EnvironmentContext::OnBeforeFrame,
        EnvironmentContext::RenderUI,
        Raytracing::RaytracingContext::ReconstructTopLevelAcceleration,
        Decals::DecalContext::UpdateDecals,
        Fog::VolumetricFogContext::UpdateFogVolumes,
        Particles::ParticleContext::UpdateParticles,
        Raytracing::RaytracingContext::UpdateResources,
        Raytracing::RaytracingContext::RenderUI,
        ::Terrain::TerrainContext::RenderUI,
        Lighting::LightContext::UpdateShadowCascades,
        ObserverContext::RunVisibilityTests,
        ObserverContext::GenerateDrawLists,
    };

    Util::Array<Graphics::ViewDependentCall> preLogicViewCalls =
    {
        Particles::ParticleContext::OnPrepareView,
        Im3d::Im3dContext::OnPrepareView,
        PostEffects::SSAOContext::UpdateViewDependentResources,
        PostEffects::HistogramContext::UpdateViewResources,
        GI::DDGIContext::UpdateActiveVolumes,
        Lighting::LightContext::OnPrepareView,
        ::Terrain::TerrainContext::CullPatches,
        Vegetation::VegetationContext::UpdateViewResources
    };

    Util::Array<Graphics::ViewIndependentCall> postLogicCalls =
    {
        Dynui::ImguiContext::EndFrame,
        Clustering::ClusterContext::UpdateResources,
        Raytracing::RaytracingContext::UpdateTransforms,

        // At the very latest point, wait for work to finish
        ::Terrain::TerrainContext::UpdateLOD,
        ModelContext::WaitForWork,
        Lighting::LightContext::UpdateLights,
        Raytracing::RaytracingContext::WaitForJobs,
        Characters::CharacterContext::WaitForCharacterJobs,
        Particles::ParticleContext::WaitForParticleUpdates,
        ObserverContext::WaitForVisibility
    };

    Util::Array<Graphics::ViewDependentCall> postLogicViewCalls =
    {
        
    };

    this->gfxServer->SetupPreLogicCalls(preLogicCalls);
    this->gfxServer->SetupPreLogicViewCalls(preLogicViewCalls);
    this->gfxServer->SetupPostLogicCalls(postLogicCalls);
    this->gfxServer->SetupPostLogicViewCalls(postLogicViewCalls);

    // Attach managers
    this->graphicsManager = GraphicsManager::Create();
    this->cameraManager = CameraManager::Create();

    this->AttachManager(this->graphicsManager);
    this->AttachManager(this->cameraManager);
#if WITH_NEBULA_EDITOR
    // The world exists by now, so the editor's edit-mode transform processors can go in
    RegisterEditorProcessors();
#endif

    FrameScript_default::SetupPipelines();
    FrameScript_shadows::SetupPipelines();
    if (this->defaultView != Graphics::InvalidViewId)
        this->defaultViewHandle = CameraManager::RegisterView(this->defaultView);
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsFeatureUnit::OnBeforeCleanup(Game::World* world)
{
    ClearRuntimeAttachPendingWorld(world);
    FeatureUnit::OnBeforeCleanup(world);
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsFeatureUnit::OnDeactivate()
{
#if WITH_NEBULA_EDITOR
    this->CompleteScreenshotRequests(false);
    Editor::EditorFeatureRegistry::ClearScreenshotCapture(this);
    // The delegates are taken back before the contexts they draw through go away. The panel itself is
    // released by the editor, which has to be deactivated before this feature for that to be in order
    ClearEditorContributions();
#endif

    this->RemoveManager(this->cameraManager);
    this->RemoveManager(this->graphicsManager);
    this->cameraManager = nullptr;
    this->graphicsManager = nullptr;
    Raytracing::RaytracingContext::Discard();
    Im3d::Im3dContext::Discard();
    Dynui::ImguiContext::Discard();
#if WITH_NEBULA_ADDON_TBUI
    TBUI::TBUIContext::Discard();
#endif
#if WITH_NEBULA_ADDON_RMLUI
    RmlUi::RmlUiContext::Discard();
#endif
    FeatureUnit::OnDeactivate();
    if (this->mainWindow != CoreGraphics::InvalidWindowId)
        CoreGraphics::DestroyWindow(this->mainWindow);
    if (this->defaultView != Graphics::InvalidViewId)
        this->gfxServer->DiscardView(this->defaultView);
    ObserverContext::Discard();
    // what the terrains loaded and made, they are still set up when the game ends
    ::Terrain::TerrainContext::Discard();
    Lighting::LightContext::Discard();
    Decals::DecalContext::Discard();
    Fog::VolumetricFogContext::Discard();

    this->gfxServer->Close();
    this->inputServer->Close();
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsFeatureUnit::OnBeginFrame()
{
    FeatureUnit::OnBeginFrame();

#if WITH_NEBULA_EDITOR
    // Reads what the last frame left behind, so it goes before anything of this frame
    FrameBenchmark::Update();
#endif

    // Do potential new-frame stuff for window, such as resize
    N_MARKER_BEGIN(ResizeWindows, App)
    const auto& windows = Graphics::GraphicsServer::Instance()->GetWindows();
    for (const auto& window : windows)
        CoreGraphics::WindowNewFrame(window);

    // The main view draws to the main window, so its viewport follows the window size. The frame
    // script grows its textures when the viewport outgrows them
    if (this->defaultView != Graphics::InvalidViewId && this->mainWindow != CoreGraphics::InvalidWindowId)
    {
        const CoreGraphics::DisplayMode mode = CoreGraphics::WindowGetDisplayMode(this->mainWindow);
        const Math::rectangle<int>& viewport = Graphics::ViewGetViewport(this->defaultView);
        if (viewport.width() != mode.GetWidth() || viewport.height() != mode.GetHeight())
        {
            Graphics::ViewSetViewport(this->defaultView, Math::rectangle<int>(0, 0, mode.GetWidth(), mode.GetHeight()));
        }
    }
    N_MARKER_END()

    this->inputServer->BeginFrame();

    N_MARKER_BEGIN(PollWindows, CoreGraphics)
    CoreGraphics::WindowPollEvents();
    N_MARKER_END()

    N_MARKER_BEGIN(Input, Input)
    this->inputServer->OnFrame();
    N_MARKER_END()

    // A windowless run never draws: the render contexts' per-frame logic runs for the frame that
    // would be drawn, so with no window there is none, and the work is skipped. The contexts
    // themselves still exist, which is what reading and writing scene files through them needs
    if (this->windowless)
        return;

    this->gfxServer->RunPreLogic();

    switch (Core::CVarReadInt(this->r_debug))
    {
    case 2:
        this->gfxServer->RenderDebug(0);
        [[fallthrough]];
    case 1:
        Game::GameServer::Instance()->RenderDebug();
    default:
        break;
    }
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsFeatureUnit::OnBeforeViews()
{
    FeatureUnit::OnBeforeViews();
    if (this->windowless)
        return;
    this->gfxServer->RunPostLogic();
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsFeatureUnit::OnFrame()
{
    FeatureUnit::OnFrame();
    if (this->windowless)
        return;
    this->gfxServer->Render();
}

#if WITH_NEBULA_EDITOR
//------------------------------------------------------------------------------
/**
*/
void
GraphicsFeatureUnit::RequestScreenshotResponse(const Ptr<Http::HttpRequest>& request)
{
    if (request.isvalid() && !request->Handled())
        this->pendingScreenshotRequests.Append(request);
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsFeatureUnit::CompleteScreenshotRequests(bool capture)
{
    for (IndexT i = 0; i < this->pendingScreenshotRequests.Size(); i++)
    {
        Ptr<Http::HttpRequest> request = this->pendingScreenshotRequests[i];
        if (request->Handled())
            continue;

        bool captured = false;
        if (capture && !this->windowless && this->mainWindow != CoreGraphics::InvalidWindowId)
        {
            const Ptr<IO::Stream>& stream = request->GetResponseContentStream();
            captured = CoreGraphics::SaveScreenshot(CoreGraphics::ImageFileFormat::PNG, stream) == CoreGraphics::ImageFileFormat::PNG;
            if (captured)
                stream->SetMediaType(IO::MediaType("image/png"));
        }

        request->SetStatus(captured ? Http::HttpStatus::OK :
            (capture ? Http::HttpStatus::InternalServerError : Http::HttpStatus::ServiceUnavailable));
        request->SetHandled(true);
    }
    this->pendingScreenshotRequests.Clear();
}
#endif

//------------------------------------------------------------------------------
/**
*/
void
GraphicsFeatureUnit::OnEndFrame()
{
    FeatureUnit::OnEndFrame();

    if (this->windowless)
    {
#if WITH_NEBULA_EDITOR
        this->CompleteScreenshotRequests(false);
#endif
        // nothing was drawn to finish or present, but inputs still close their frame
        this->inputServer->EndFrame();
        return;
    }

    // Finish up the frame and present the current framebuffer
    this->gfxServer->EndFrame();
#if WITH_NEBULA_EDITOR
    this->CompleteScreenshotRequests(true);
#endif
    N_MARKER_BEGIN(Present, App);
    const auto& windows = Graphics::GraphicsServer::Instance()->GetWindows();
    for (const auto& window : windows)
        CoreGraphics::WindowPresent(window, App::GameApplication::FrameIndex);
    
    N_MARKER_END();

    // Trigger a new frame
    this->gfxServer->NewFrame();
    this->inputServer->EndFrame();

}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsFeatureUnit::OnRenderDebug()
{
    FeatureUnit::OnRenderDebug();
}

} // namespace GraphicsFeature
