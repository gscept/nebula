//------------------------------------------------------------------------------
//  @file graphicsfeature/editor/graphicseditor.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "application/stdneb.h"
#include "graphicsfeature/editor/graphicseditor.h"
#include "graphicsfeature/editor/graphicsprofilerpanel.h"

#if WITH_NEBULA_EDITOR
#include "graphicsfeature/components/model.h"
#include "graphicsfeature/components/particle.h"
#include "graphicsfeature/components/decal.h"
#include "graphicsfeature/components/lighting.h"
#include "graphicsfeature/components/gi.h"
#include "basegamefeature/components/position.h"
#include "basegamefeature/components/orientation.h"
#include "basegamefeature/components/scale.h"
#include "game/processor.h"
#include "decals/decalcontext.h"
#include "coregraphics/resourcetable.h"
#include "gi/ddgicontext.h"
#include "io/assignregistry.h"
#include "graphics/graphicsserver.h"
#include "graphics/cameracontext.h"
#include "graphics/globalconstants.h"
#include "clustering/clustercontext.h"
#include "lighting/lightcontext.h"
#include "models/modelcontext.h"
#include "terrain/terraincontext.h"
#include "graphics/environmentcontext.h"
#include "visibility/visibilitycontext.h"
#include "debug/debugdraw.h"
#include "dynui/im3d/im3dcontext.h"
#include "dynui/imguicontext.h"
#include "math/rectangle.h"
#include "neweditor/api/editorfeature.h"
#include "neweditor/api/gizmo.h"
#include "neweditor/api/shell.h"
#include "neweditor/model/scene.h"
#include "game/filter.h"
#include "editorassets/assettype.h"
#include "graphicsfeature/editor/assets/texturedocument.h"
#include "graphicsfeature/editor/assets/materialdocument.h"
#include "graphicsfeature/editor/assets/modeldocument.h"
#include "graphicsfeature/editor/assets/particledocument.h"
#include "graphicsfeature/editor/assets/assetpreview.h"
#include "editorassets/asseteditorpanel.h"
#include "editorassets/importpanel.h"
#include "frame/editorview.h"
#include "frame/default.h"
#include "graphicsfeature/graphicsfeatureunit.h"
#include "graphicsfeature/managers/cameramanager.h"
#include "graphicsfeature/editor/rendersettings.h"
#include "graphicsfeature/editor/environmentpanel.h"
#include "graphicsfeature/editor/resourcespanel.h"
#include "graphicsfeature/editor/terrain/terraineditor.h"
#include "imgui.h"

namespace GraphicsFeature
{

__ImplementClass(GraphicsFeature::GraphicsViewportPanel, 'GVVP', Editor::ViewportPanel);

// The name the frame script inspector shows this view under
static const Util::StringAtom EditorViewName("editorview");

// The planes the panel's camera uses. The frame script reads them from the camera settings
static const float NearPlane = 0.01f;
static const float FarPlane = 1000.0f;

//------------------------------------------------------------------------------
/**
*/
uint32_t
DebugFlags(int flags)
{
    return flags != 0 ? (uint32_t)flags : (uint32_t)Debug::DrawFlag_CheckDepth;
}

//------------------------------------------------------------------------------
/**
*/
void
DrawLine(const Math::vec3& from, const Math::vec3& to, const Math::vec4& color, float width, int flags)
{
    Debug::DrawLine(from, to, width, color, DebugFlags(flags));
}

//------------------------------------------------------------------------------
/**
*/
void
DrawBox(const Math::bbox& box, const Math::vec4& color, float width, int flags)
{
    Debug::DrawBox(box, color, DebugFlags(flags), width);
}

//------------------------------------------------------------------------------
/**
    The unit cube at a transform, which is what a gizmo that turns its own box draws.
*/
void
DrawBoxTransform(const Math::mat4& transform, const Math::vec4& color, float width, int flags)
{
    Debug::DrawBox(transform, color, DebugFlags(flags), width);
}

//------------------------------------------------------------------------------
/**
*/
void
DrawPoint(const Math::vec3& position, const Math::vec4& color, float size, int flags)
{
    Debug::DrawPoint(position, size, color, DebugFlags(flags));
}

//------------------------------------------------------------------------------
/**
    A ring in a plane. How many lines the ring is cut into is this side's, because this is the side
    that knows how a ring looks on its canvas.
*/
void
DrawCircle(const Math::vec3& center, float radius, const Math::vec3& normal, const Math::vec4& color, float width, int flags)
{
    Debug::DrawCircle(center, radius, normal, color, width, DebugFlags(flags));
}

//------------------------------------------------------------------------------
/**
    The box around what the frame script draws for a model. This is the local box, which is what the
    editor puts where the entity stands.
*/
bool
ModelBounds(Game::World* world, Game::Entity entity, Math::bbox& out)
{
    if (world == nullptr || entity == Game::Entity::Invalid())
        return false;

    if (!world->HasComponent<GraphicsFeature::Model>(entity))
        return false;

    // the render state of a model lives on the runtime half the Model component attaches
    if (!world->HasComponent<GraphicsFeature::ModelRuntime>(entity))
        return false;

    const GraphicsFeature::ModelRuntime& runtime = world->GetComponent<GraphicsFeature::ModelRuntime>(entity);
    if (runtime.graphicsEntityId == uint(-1))
        return false;

    // ComputeBoundingBox answers in world space, and the editor puts the box where the entity stands,
    // so it is taken back through the model's transform first. Without this an entity away from the
    // origin is picked and outlined at twice its position. The inverse is affine only up to float
    // error in its last column, which the affine transform warns about every frame, so the box goes
    // through the general one
    const Graphics::GraphicsEntityId gid(runtime.graphicsEntityId);
    Math::bbox box = Models::ModelContext::ComputeBoundingBox(gid);
    if (box.pmin == box.pmax)
    {
        return false;   // no nodes yet, the model is still loading
    }
    box.transform(Math::inverse(Models::ModelContext::GetTransform(gid)));
    out = box;
    return true;
}

//------------------------------------------------------------------------------
/**
    The keys a text field did not take. The shell is read when a key arrives, because the editor opens
    after this feature attaches.
*/
bool
ForwardKey(Input::Key::Code key, bool isPress, Input::Modifier::Code mods)
{
    Editor::Shell* shell = Editor::EditorFeatureRegistry::GetShell();
    if (shell == nullptr)
        return false;

    return shell->OnKey(key, isPress, mods);
}

//------------------------------------------------------------------------------
/**
*/
GraphicsViewportPanel* GraphicsViewportPanel::instance = nullptr;

//------------------------------------------------------------------------------
/**
*/
GraphicsViewportPanel::GraphicsViewportPanel() :
    view(Graphics::InvalidViewId),
    camera(Graphics::InvalidGraphicsEntityId),
    directionalLight(Graphics::InvalidGraphicsEntityId),
    textureId(0),
    scriptWidth(0),
    scriptHeight(0),
    probeCamera(Graphics::InvalidGraphicsEntityId)
{
    GraphicsViewportPanel::instance = this;
}

//------------------------------------------------------------------------------
/**
*/
Graphics::GraphicsEntityId
GraphicsViewportPanel::GetViewportLight()
{
    return GraphicsViewportPanel::instance != nullptr ? GraphicsViewportPanel::instance->directionalLight : Graphics::InvalidGraphicsEntityId;
}

//------------------------------------------------------------------------------
/**
*/
Graphics::GraphicsEntityId
GraphicsViewportPanel::GetViewportCamera()
{
    return GraphicsViewportPanel::instance != nullptr ? GraphicsViewportPanel::instance->camera : Graphics::InvalidGraphicsEntityId;
}

//------------------------------------------------------------------------------
/**
*/
Graphics::ViewId
GraphicsViewportPanel::GetViewportView()
{
    return GraphicsViewportPanel::instance != nullptr ? GraphicsViewportPanel::instance->view : Graphics::InvalidViewId;
}

//------------------------------------------------------------------------------
/**
    The canvas draws with the editor's script in every view mode for now, so the game's shading and
    the camera effects never show on it.
*/
bool
GraphicsViewportPanel::ShowsFullPipeline()
{
    return false;
}

//------------------------------------------------------------------------------
/**
    The editor's frame script draws the terrain like the game's does, with pipelines for its own passes
*/
static void
SetupTerrain()
{
    using ::Terrain::TerrainContext;
    static CoreGraphics::PipelineId prepassPipeline = CoreGraphics::InvalidPipelineId;
    static CoreGraphics::PipelineId resolvePipeline = CoreGraphics::InvalidPipelineId;

    FrameScript_editorview::RegisterSubgraphPipelines_TerrainPrepass_Render([](const CoreGraphics::RenderPassId pass)
    {
        if (prepassPipeline != CoreGraphics::InvalidPipelineId)
        {
            CoreGraphics::DestroyGraphicsPipeline(prepassPipeline);
        }
        prepassPipeline = TerrainContext::CreatePrepassPipeline(pass);
    });
    FrameScript_editorview::RegisterSubgraphSync_TerrainPrepass_Render(TerrainContext::SyncPrepass);
    FrameScript_editorview::RegisterSubgraph_TerrainPrepass_Render([](const CoreGraphics::CmdBufferId cmdBuf, const CoreGraphics::QueueType queue, const Math::rectangle<int>& viewport, const IndexT frame, const IndexT bufferIndex)
    {
        TerrainContext::DrawPrepass(cmdBuf, prepassPipeline, bufferIndex);
    });

    FrameScript_editorview::RegisterSubgraphPipelines_TerrainResolve_Render([](const CoreGraphics::RenderPassId pass)
    {
        if (resolvePipeline != CoreGraphics::InvalidPipelineId)
        {
            CoreGraphics::DestroyGraphicsPipeline(resolvePipeline);
        }
        resolvePipeline = TerrainContext::CreateResolvePipeline(pass);
    });
    FrameScript_editorview::RegisterSubgraphSync_TerrainResolve_Render(TerrainContext::SyncResolve);
    FrameScript_editorview::RegisterSubgraph_TerrainResolve_Render([](const CoreGraphics::CmdBufferId cmdBuf, const CoreGraphics::QueueType queue, const Math::rectangle<int>& viewport, const IndexT frame, const IndexT bufferIndex)
    {
        TerrainContext::DrawResolve(cmdBuf, resolvePipeline, bufferIndex);
    });
}

//------------------------------------------------------------------------------
/**
*/
GraphicsViewportPanel::~GraphicsViewportPanel()
{
    if (GraphicsViewportPanel::instance == this)
        GraphicsViewportPanel::instance = nullptr;

    if (this->view != Graphics::InvalidViewId && Graphics::GraphicsServer::HasInstance())
    {
        FrameScript_default::SetCondition_SceneVisible(true);
        Lighting::LightContext::SetShadowCascadeView(Graphics::InvalidViewId);
        Clustering::ClusterContext::SetView(Graphics::InvalidViewId);
        ::Terrain::TerrainContext::SetView(Graphics::InvalidViewId, CoreGraphics::InvalidTextureId);
        Graphics::SetSceneDepthTexture(CoreGraphics::InvalidTextureId);
        Im3d::Im3dContext::SetView(Graphics::InvalidViewId);
        Graphics::GraphicsServer::Instance()->DiscardView(this->view);
    }

    if (this->camera != Graphics::InvalidGraphicsEntityId)
    {
        if (Graphics::CameraContext::IsEntityRegistered(this->camera))
        {
            Graphics::CameraContext::RemoveLODCamera(this->camera);
            Graphics::CameraContext::DeregisterEntityImmediate(this->camera);
        }

        if (Visibility::ObserverContext::IsEntityRegistered(this->camera))
            Visibility::ObserverContext::DeregisterEntityImmediate(this->camera);

        Graphics::DestroyEntity(this->camera);
    }

    if (this->probeCamera != Graphics::InvalidGraphicsEntityId)
    {
        if (Graphics::CameraContext::IsEntityRegistered(this->probeCamera))
            Graphics::CameraContext::DeregisterEntityImmediate(this->probeCamera);

        Graphics::DestroyEntity(this->probeCamera);
    }

    if (this->directionalLight != Graphics::InvalidGraphicsEntityId)
    {
        if (Lighting::LightContext::IsEntityRegistered(this->directionalLight))
            Lighting::LightContext::DeregisterEntityImmediate(this->directionalLight);

        Graphics::DestroyEntity(this->directionalLight);
    }

    if (this->textureId != 0)
        Dynui::DeallocateImguiTextureId((Ids::Id32)this->textureId);
}

//------------------------------------------------------------------------------
/**
    The view, the camera and the light are made here, before the base prepares the panel, because the
    base asks for a target at once.

    The pipelines are set up after that first target, because the script sizes its textures there. The
    draw subgraphs are registered at the graphics feature's activation, which is before this.

    The icon face is added here too. ImGui needs a context for the atlas, and the context is made at
    the graphics feature's activation, which is before this.
*/
bool
GraphicsViewportPanel::OnSetup()
{
    if (!Graphics::GraphicsServer::HasInstance())
        return false;

    this->view = Graphics::GraphicsServer::Instance()->CreateView(EditorViewName, FrameScript_editorview::Run,
        Math::rectangle<int>(0, 0, this->InitialTargetWidth, this->InitialTargetHeight),
        Graphics::PRIMARY_STAGE_MASK);
    if (this->view == Graphics::InvalidViewId)
        return false;

    this->camera = Graphics::CreateEntity();
    Graphics::CameraContext::RegisterEntity(this->camera);
    Graphics::CameraContext::AddLODCamera(this->camera);
    Visibility::ObserverContext::RegisterEntity(this->camera);
    Visibility::ObserverContext::Setup(this->camera, Visibility::VisibilityEntityType::Camera,
        Graphics::PRIMARY_STAGE_MASK);
    Graphics::ViewSetCamera(this->view, this->camera);

    this->directionalLight = Graphics::GraphicsServer::Instance()->CreateGraphicsEntity();
    Lighting::LightContext::RegisterEntity(this->directionalLight);
    Lighting::LightContext::SetupDirectionalLight(this->directionalLight,
        {
            .view = this->view,
            .color = Math::vec3(1.0f),
            .intensity = 50.0f,
            .zenith = Math::deg2rad(70.0f),
            .azimuth = 0.0f,
            .stageMask = Graphics::PRIMARY_STAGE_MASK,
            .castShadows = false
        });

    // The shapes are drawn into this view, so the gizmo scale follows the canvas
    Im3d::Im3dContext::SetView(this->view);

    // While the canvas is open it is what is on screen, the game's view is behind it
    Lighting::LightContext::SetShadowCascadeView(this->view);

    this->textureId = Dynui::AllocateImguiTextureId({});

    // The base asks for a target at once, which is where the script gets its size. The pipelines are
    // set up after that, and after the graphics feature has registered the draw subgraphs, which is at
    // its activation
    const bool ok = Editor::ViewportPanel::OnSetup();
    if (!ok)
        return false;

    SetupTerrain();
    SetupWireframe();
    FrameScript_editorview::SetupPipelines();
    return true;
}

//------------------------------------------------------------------------------
/**
    The canvas size is given to the frame script here, because that is what sizes its textures. The
    output is the canvas, so the image is drawn at the size the panel asked for.

    The scene is drawn later in the frame, so the image the panel shows is the one the previous frame
    produced.
*/
ImTextureID
GraphicsViewportPanel::OnTarget(int width, int height)
{
    if (this->textureId == 0)
        return 0;

    if (width != this->scriptWidth || height != this->scriptHeight)
    {
        FrameScript_editorview::Initialize(width, height);
        this->scriptWidth = width;
        this->scriptHeight = height;
    }

    Graphics::ViewSetViewport(this->view, Math::rectangle<int>(0, 0, width, height));
    Graphics::ViewEnable(this->view);

    // The editor covers the whole window, so the game's script only has to draw its scene when the canvas shows it. The
    // rest of the script still runs, it makes the shadows, the light lists and the editor's own UI
    const bool sceneVisible = GraphicsViewportPanel::ShowsFullPipeline();
    FrameScript_default::SetCondition_SceneVisible(sceneVisible);
    Graphics::SetSceneDepthTexture(sceneVisible ? CoreGraphics::InvalidTextureId : FrameScript_editorview::Texture_DepthEditor());

    // The light lists have to be the ones of the view the canvas shows, and the terrain is only drawn by one view
    const Graphics::ViewId shownView = sceneVisible ? Graphics::InvalidViewId : this->view;
    Clustering::ClusterContext::SetView(shownView);
    ::Terrain::TerrainContext::SetView(shownView, FrameScript_editorview::Texture_TerrainPosBufferEditor());

    const CoreGraphics::TextureId output = FrameScript_editorview::Texture_EditorOutput();
    if (output == CoreGraphics::InvalidTextureId)
        return 0;

    Dynui::ImguiTextureId data;
    data.nebulaHandle = output;
    data.rangeMin = 0.0f;
    data.rangeMax = 0.0f;
    Dynui::SetImguiTextureIdData((Ids::Id32)this->textureId, data);

    return this->textureId;
}

//------------------------------------------------------------------------------
/**
    The frame script reads the camera from the context, so this is the camera the view runs with. The
    projection is built from the panel's field of view and the canvas aspect, which are the numbers the
    passed projection was built from, because the frame script reads a projection from the camera
    settings rather than from a matrix.
*/
void
GraphicsViewportPanel::OnRender(const Math::mat4& view, const Math::mat4& projection)
{
    if (this->camera == Graphics::InvalidGraphicsEntityId)
        return;

    const float aspect = float(this->TargetWidth()) / float(this->TargetHeight());

    Graphics::CameraContext::SetView(this->camera, view);
    // an orthographic projection has 1 in its last diagonal element, its size is in the first two
    if (projection.r[3].w != 0.0f)
        Graphics::CameraContext::SetupOrthographic(this->camera, 2.0f / projection.r[0].x, 2.0f / projection.r[1].y,
            NearPlane, FarPlane, Graphics::PRIMARY_STAGE_MASK);
    else
        Graphics::CameraContext::SetupProjectionFov(this->camera, aspect, Math::deg2rad(this->FieldOfView()),
            NearPlane, FarPlane, Graphics::PRIMARY_STAGE_MASK);
    ApplyCameraEffects(this->camera);

    // The panel's own light, which is off while the level has an Environment, puts a gray surface facing it at about 8,
    // which this exposure shows at about 0.7. An Environment brings its exposure, or 0 to adapt to what the canvas shows
    const bool ownLight = Lighting::LightContext::GetIntensity(this->directionalLight) > 0.0f;
    Graphics::ViewGetViewConstants(this->view).Time_Random_Luminance_X[3] = ownLight ? 0.25f : Graphics::EnvironmentContext::GetExposure();
}

//------------------------------------------------------------------------------
/**
    The game draws with the camera the camera manager resolved for its view: the enabled Camera
    component with the highest priority, written onto the entity the view draws with. The manager
    answers which entity that is, and the panel shows the same one. When no camera drives the view,
    what the scene authored is read straight off its transform and settings instead, so the Game
    mode can still look through what the scene named.

    The game entity is the one holding the Camera component, which is what lets the panel name the
    camera in its overlay.
*/
bool
GraphicsViewportPanel::OnGameView(Game::Entity& camera, Math::mat4& view, Math::mat4& projection, float aspect)
{
    if (!GraphicsFeatureUnit::HasInstance())
        return false;

    const Graphics::ViewId gameView = GraphicsFeatureUnit::Instance()->GetDefaultView();
    if (gameView == Graphics::InvalidViewId)
        return false;

    const Graphics::GraphicsEntityId viewCamera = Graphics::ViewGetCamera(gameView);
    if (viewCamera == Graphics::InvalidGraphicsEntityId || viewCamera == this->camera)
        return false;

    const uint viewHandle = GraphicsFeatureUnit::Instance()->GetDefaultViewHandle();
    const Game::Entity driving = CameraManager::GetActiveCamera(viewHandle);
    if (driving != Game::Entity::Invalid())
    {
        // the camera manager drove the view's camera from this entity this frame
        camera = driving;
        view = Graphics::CameraContext::GetView(viewCamera);
        projection = Graphics::CameraContext::GetProjection(viewCamera);
        return true;
    }

    Editor::Scene* scene = this->core != nullptr ? this->core->GetScene() : nullptr;
    if (scene != nullptr)
    {
        Game::World* world = scene->GetSimWorld();
        Game::Filter filter = Game::FilterBuilder().Including<GraphicsFeature::Camera>().Including<Game::Entity>()
            .Including<Game::Position>().Including<Game::Orientation>().Build();
        Game::Dataset data = world->Query(filter);
        for (int v = 0; v < data.numViews && camera == Game::Entity::Invalid(); v++)
        {
            Game::Dataset::View const& row = data.views[v];
            const GraphicsFeature::Camera* cameras = (const GraphicsFeature::Camera*)row.buffers[0];
            const Game::Entity* entities = (const Game::Entity*)row.buffers[1];
            const Game::Position* positions = (const Game::Position*)row.buffers[2];
            const Game::Orientation* orientations = (const Game::Orientation*)row.buffers[3];
            for (uint16_t i = 0; i < row.numInstances && camera == Game::Entity::Invalid(); i++)
            {
                if (!row.validInstances.IsSet(i))
                    continue;

                camera = entities[i];
                // no camera drives the view, read this one as authored. The camera looks down its
                // own -z. The projection is built on a scratch camera, so the game view's own is
                // untouched
                if (this->probeCamera == Graphics::InvalidGraphicsEntityId)
                {
                    this->probeCamera = Graphics::CreateEntity();
                    Graphics::CameraContext::RegisterEntity(this->probeCamera);
                }
                Math::mat4 transform = Math::translation(positions[i]) * Math::rotationquat(orientations[i]);
                view = Math::inverse(transform);
                if (cameras[i].projectionMode == GraphicsFeature::ProjectionMode::Orthographic)
                    Graphics::CameraContext::SetupOrthographic(this->probeCamera, cameras[i].orthographicWidth,
                        cameras[i].orthographicWidth * aspect, cameras[i].zNear, cameras[i].zFar);
                else
                    Graphics::CameraContext::SetupProjectionFov(this->probeCamera, aspect, Math::deg2rad(cameras[i].fieldOfView),
                        cameras[i].zNear, cameras[i].zFar, Graphics::PRIMARY_STAGE_MASK);
                projection = Graphics::CameraContext::GetProjection(this->probeCamera);
            }
        }
        Game::DestroyFilter(filter);
    }

    if (camera == Game::Entity::Invalid())
    {
        // nothing in the scene drives a camera, take the game view's own
        view = Graphics::CameraContext::GetView(viewCamera);
        projection = Graphics::CameraContext::GetProjection(viewCamera);
        return true;
    }
    return true;
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsViewportPanel::OnLockMouse(bool locked)
{
    if (CoreGraphics::MainWindow == CoreGraphics::InvalidWindowId)
        return;

    CoreGraphics::WindowSetCursorLocked(CoreGraphics::MainWindow, locked);
    CoreGraphics::WindowSetCursorVisible(CoreGraphics::MainWindow, !locked);
}

//------------------------------------------------------------------------------
/**
    The engine has no way to put the cursor somewhere, so a drag that holds the cursor is not
    re-centered. It stops at the edge of the window.
*/
void
GraphicsViewportPanel::OnWarpMouse(const Math::vec2& pos)
{
}

//------------------------------------------------------------------------------
/**
    While the cursor is locked ImGui reports no position for it, so the movement is the one the display
    events have been giving the context.
*/
Math::vec2
GraphicsViewportPanel::OnMouseDelta() const
{
    const ImGuiIO& io = ImGui::GetIO();
    return Math::vec2(io.MouseDelta.x, io.MouseDelta.y);
}

//------------------------------------------------------------------------------
/**
    A view that is not shown would still be rendered, so it is turned off here. The game's view still
    runs, but it doesn't draw its scene, the other panels cover it.
*/
void
GraphicsViewportPanel::OnCanvasClosed()
{
    if (this->view != Graphics::InvalidViewId)
        Graphics::ViewDisable(this->view);
    Clustering::ClusterContext::SetView(Graphics::InvalidViewId);
    ::Terrain::TerrainContext::SetView(Graphics::InvalidViewId, CoreGraphics::InvalidTextureId);
}

//------------------------------------------------------------------------------
/**
    The asset types the render side owns, with the work file each is authored in. The export side
    of each mapping is the graphics server's, because a game loads the exported files without the
    editor. A type with an editor opens its documents in the asset editor.
*/
static void
RegisterAssetTypes()
{
    using OpenDelegate = Util::Delegate<void(const IO::Path&)>;
    using CreateDelegate = Util::Delegate<bool(const IO::Path&, const IO::URI&, const Util::String&, Util::String&)>;
    using VariantsDelegate = Util::Delegate<void(Util::Array<Util::String>&)>;
    // models and textures are imported from source files, the importer takes them in again
    using ReimportDelegate = Util::Delegate<bool(const IO::Path&, Util::String&)>;
    // Packaging a model writes its meshes, and for a model that has them its animation, skeleton and
    // physics, under the model's folder and file, so a field that takes one of those takes a model
    Editor::AssetTypeRegistry::Register({ .type = "mdl", .workExtension = "nasset", .name = "Model", .icon = "box",
        .exports = { "msh", "ani", "ske", "phys" },
        .open = OpenDelegate::FromFunction<&ModelDocument::OpenAsset>(),
        .reimport = ReimportDelegate::FromFunction<&Editor::ImportPanel::Reimport>() });
    Editor::AssetTypeRegistry::Register({ .type = "tex", .workExtension = "natex", .name = "Texture", .icon = "image",
        .open = OpenDelegate::FromFunction<&TextureDocument::OpenAsset>(),
        .reimport = ReimportDelegate::FromFunction<&Editor::ImportPanel::Reimport>() });
    Editor::AssetTypeRegistry::Register({ .type = "mat", .workExtension = "namat", .name = "Material", .icon = "palette",
        .variants = VariantsDelegate::FromFunction<&MaterialDocument::ListTemplates>(),
        .create = CreateDelegate::FromFunction<&MaterialDocument::CreateAsset>(),
        .open = OpenDelegate::FromFunction<&MaterialDocument::OpenAsset>() });
    Editor::AssetTypeRegistry::Register({ .type = "par", .workExtension = "napar", .name = "Particle", .icon = "sparkles",
        .create = CreateDelegate::FromFunction<&ParticleDocument::CreateAsset>(),
        .open = OpenDelegate::FromFunction<&ParticleDocument::OpenAsset>() });
}

//------------------------------------------------------------------------------
/**
    A model asset dropped on the viewport is an entity that draws it
*/
static void
DropModel(Editor::EditorDroppedAsset& entity)
{
    GraphicsFeature::Model model;
    model.resource = entity.asset.AsString();
    entity.Add(Game::GetComponentId<GraphicsFeature::Model>(), &model, sizeof(model));
}

//------------------------------------------------------------------------------
/**
    A particle effect dropped on the viewport is an entity that plays it
*/
static void
DropParticle(Editor::EditorDroppedAsset& entity)
{
    GraphicsFeature::Particle particle;
    particle.resource = entity.asset.AsString();
    entity.Add(Game::GetComponentId<GraphicsFeature::Particle>(), &particle, sizeof(particle));
}

/// the types registered above, taken back when the feature stops
static const char* const AssetTypeNames[] = { "mdl", "tex", "mat", "par" };

//------------------------------------------------------------------------------
/**
    The panel is the editor's half, so this is only the render half: the shapes, the keys, the
    asset types and the panel itself.
*/
void
RegisterEditorContributions()
{
    // The editor's file browser and dialogs start in 'work:'. A Nebula project keeps that folder under
    // its root, which the old editor reached as 'proj:work/'
    if (!IO::AssignRegistry::Instance()->HasAssign("work"))
    {
        IO::AssignRegistry::Instance()->SetAssign(IO::Assign("work", "proj:work"));
    }

    Editor::Gizmo::Interface gizmoInterface;
    gizmoInterface.line = Editor::Gizmo::LineDelegate::FromFunction<&DrawLine>();
    gizmoInterface.box = Editor::Gizmo::BoxDelegate::FromFunction<&DrawBox>();
    gizmoInterface.boxTransform = Editor::Gizmo::BoxTransformDelegate::FromFunction<&DrawBoxTransform>();
    gizmoInterface.point = Editor::Gizmo::PointDelegate::FromFunction<&DrawPoint>();
    gizmoInterface.circle = Editor::Gizmo::CircleDelegate::FromFunction<&DrawCircle>();
    gizmoInterface.bounds = Editor::Gizmo::BoundsDelegate::FromFunction<&ModelBounds>();
    Editor::Gizmo::Fill(gizmoInterface);

    Dynui::ImguiContext::SetKeyCallback(
        Util::Delegate<bool(Input::Key::Code, bool, Input::Modifier::Code)>::FromFunction<&ForwardKey>());

    RegisterAssetTypes();
    Editor::EditorFeatureRegistry::RegisterAssetDrop("mdl", Util::Delegate<void(Editor::EditorDroppedAsset&)>::FromFunction<&DropModel>());
    Editor::EditorFeatureRegistry::RegisterAssetDrop("par", Util::Delegate<void(Editor::EditorDroppedAsset&)>::FromFunction<&DropParticle>());

    Editor::EditorFeatureRegistry::RegisterPanel(GraphicsViewportPanel::Create());
    Editor::EditorFeatureRegistry::RegisterPanel(GraphicsProfilerPanel::Create());
    Editor::EditorFeatureRegistry::RegisterPanel(EnvironmentPanel::Create());
    Editor::EditorFeatureRegistry::RegisterPanel(ResourcesPanel::Create());
    RegisterRenderSettings();
    TerrainPanel::Register();
}

//------------------------------------------------------------------------------
/**
    Taken back here rather than by the editor, because the editor never knew who filled them.
*/
void
ClearEditorContributions()
{
    Editor::Gizmo::Clear();
    Dynui::ImguiContext::SetKeyCallback(Util::Delegate<bool(Input::Key::Code, bool, Input::Modifier::Code)>());
    // the exit stops the features in the order they started, so the editor may still have these open.
    // Their documents hold models and textures, which go before the contexts they are registered in
    for (const char* type : AssetTypeNames)
    {
        Editor::AssetEditorPanel::CloseDocumentsOf(type);
        Editor::AssetTypeRegistry::Unregister(type);
    }
    AssetPreview::Destroy();
    ClearRenderSettings();
    TerrainPanel::Clear();
}

//------------------------------------------------------------------------------
/**
    The graphics manager's transform processors only run while the world plays, so a move the editor
    makes in editor mode never reaches the render contexts. These run in editor mode too. They are the
    old editor's, which had the same problem.
*/
void
RegisterEditorProcessors()
{
    Game::World* world = Game::GetWorld(WORLD_DEFAULT);

    Game::ProcessorBuilder(world, "GraphicsEditor.UpdateModelTransforms"_atm)
        .On("OnEndFrame")
        .OnlyModified()
        .RunInEditor()
        .Func(
            [](Game::World* world, Game::Position const& pos, Game::Orientation const& orient, Game::Scale const& scale, GraphicsFeature::ModelRuntime const& runtime)
            {
                Models::ModelContext::SetTransform(runtime.graphicsEntityId, Math::trs(pos, orient, scale));
            }
        )
        .Build();

    Game::ProcessorBuilder(world, "GraphicsEditor.UpdatePointLightPositions"_atm)
        .On("OnEndFrame")
        .OnlyModified()
        .RunInEditor()
        .Func(
            [](Game::World* world, Game::Position const& pos, GraphicsFeature::PointLightRuntime const& runtime)
            {
                Lighting::LightContext::SetPosition(runtime.graphicsEntityId, pos);
            }
        )
        .Build();

    Game::ProcessorBuilder(world, "GraphicsEditor.UpdateSpotLightTransform"_atm)
        .On("OnEndFrame")
        .OnlyModified()
        .RunInEditor()
        .Func(
            [](Game::World* world, Game::Position const& pos, Game::Orientation const& rot, GraphicsFeature::SpotLightRuntime const& runtime)
            {
                Lighting::LightContext::SetPosition(runtime.graphicsEntityId, pos);
                Lighting::LightContext::SetRotation(runtime.graphicsEntityId, rot);
            }
        )
        .Build();

    Game::ProcessorBuilder(world, "GraphicsEditor.UpdateAreaLightTransform"_atm)
        .On("OnEndFrame")
        .OnlyModified()
        .RunInEditor()
        .Func(
            [](Game::World* world, Game::Position const& pos, Game::Orientation const& rot, Game::Scale const& scale, GraphicsFeature::AreaLightRuntime const& runtime)
            {
                Lighting::LightContext::SetPosition(runtime.graphicsEntityId, pos);
                Lighting::LightContext::SetRotation(runtime.graphicsEntityId, rot);
                Lighting::LightContext::SetScale(runtime.graphicsEntityId, scale);
            }
        )
        .Build();

    Game::ProcessorBuilder(world, "GraphicsEditor.UpdateDecalTransform"_atm)
        .On("OnEndFrame")
        .OnlyModified()
        .RunInEditor()
        .Func(
            [](Game::World* world, Game::Position const& pos, Game::Orientation const& rot, Game::Scale const& scale, GraphicsFeature::Decal const& decal)
            {
                Decals::DecalContext::SetTransform(decal.graphicsEntityId, Math::trs(pos, rot, scale));
            }
        )
        .Build();

    Game::ProcessorBuilder(world, "GraphicsEditor.UpdateDDGIVolumeTransform"_atm)
        .On("OnEndFrame")
        .OnlyModified()
        .RunInEditor()
        .Func(
            [](Game::World* world, Game::Position const& pos, Game::Orientation const& rot, Game::Scale const& scale, GraphicsFeature::DDGIVolume const& volume)
            {
                GI::DDGIContext::SetPosition(volume.graphicsEntityId, pos);
                GI::DDGIContext::SetSize(volume.graphicsEntityId, scale);
            }
        )
        .Build();
}

} // namespace GraphicsFeature
#endif // WITH_NEBULA_EDITOR
//------------------------------------------------------------------------------
