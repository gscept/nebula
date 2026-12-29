//------------------------------------------------------------------------------
//  @file neweditor/panels/viewportpanel.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "neweditor/panels/viewportpanel.h"
#include "neweditor/api/gizmo.h"
#include "neweditor/base/palette.h"
#include "core/cvar.h"
#include "neweditor/api/editorfeature.h"
#include "neweditor/commands/addcomponentcommand.h"
#include "neweditor/commands/createentitycommand.h"
#include "neweditor/commands/setcomponentcommand.h"
#include "neweditor/console/editorcommands.h"
#include "neweditor/core/editorcore.h"
#include "neweditor/imguizmo/imguizmo.h"
#include "neweditor/input/editorkeybinds.h"
#include "neweditor/model/editcommandmanager.h"
#include "neweditor/model/scene.h"
#include "neweditor/model/selectioncontext.h"
#include "neweditor/viewtools/axisindicator.h"
#include "neweditor/viewtools/toolcontext.h"
#include "neweditor/widgets/filebrowser.h"
#include "basegamefeature/components/position.h"
#include "basegamefeature/managers/timemanager.h"
#include "game/world.h"
#include "math/bbox.h"
#include "math/line.h"
#include "math/plane.h"
#include "imgui_internal.h"

namespace Editor
{

__ImplementAbstractClass(Editor::ViewportPanel, 'VPNL', Editor::EditorPanel);

static const float DefaultFieldOfView = 70.0f;
static const float DefaultMoveSpeed = 6.0f;
static const float ShiftSpeedFactor = 10.0f;
static const float ZoomSpeed = 0.6f;
// The share of the orbit distance one pixel of an alt dolly drag moves the camera by, so a dolly
// feels the same close up and far away
static const float DollySpeed = 0.005f;

// The distance a focus stands the camera back from the selection. The base of it is the distance
// that puts the selection's bounding sphere on the edge of the field of view, and the margin is
// what keeps an object from filling the whole canvas. The minimum is for an entity whose bounds are
// a point, which would otherwise have the camera land inside it
static const float FocusMargin = 1.5f;
static const float MinFocusDistance = 1.0f;

// pie will switch to game view if true, and reset to last view when stopped
static Core::CVar* ed_focus_game_on_play = nullptr;

// alt with a mouse button navigates the way Maya does
static Core::CVar* ed_camera_alt_navigation = nullptr;

static Core::CVar* ui_game_takes_input = nullptr;

//------------------------------------------------------------------------------
/**
*/
static bool
IsPointAt(const Util::Array<Util::String>& args, IndexT start)
{
    return args.Size() >= start + 3 && args[start].IsValidFloat() && args[start + 1].IsValidFloat() && args[start + 2].IsValidFloat();
}

//------------------------------------------------------------------------------
/**
    The three words at start as a point. Only call it after IsPointAt has said they are one
*/
static Math::vec3
PointAt(const Util::Array<Util::String>& args, IndexT start)
{
    return Math::vec3(args[start].AsFloat(), args[start + 1].AsFloat(), args[start + 2].AsFloat());
}

//------------------------------------------------------------------------------
/**
*/
static Game::Entity
FindEntity(Editor::Scene* scene, const Util::String& name)
{
    const Util::Array<Editor::Editable>& editables = scene->GetEditables();
    for (IndexT i = 0; i < editables.Size(); i++)
    {
        const Editor::Editable& editable = editables[i];
        if (editable.guid.IsValid() && scene->HasInstance(editable.entity) && editable.name == name)
            return editable.entity;
    }
    return Game::Entity::Invalid();
}

//------------------------------------------------------------------------------
/**
*/
ViewportPanel::ViewportPanel() :
    fieldOfView(DefaultFieldOfView),
    orthographic(false),
    moveSpeed(DefaultMoveSpeed),
    viewMode(ViewScene),
    cameraButton(-1),
    cameraAlt(false),
    dragAnchor(Math::vec2(0, 0)),
    mouseDownOnCanvas(false),
    focused(false),
    gameCamera(Game::Entity::Invalid()),
    autoViewMode(-1),
    wasPlaying(false),
    assetDrop(Game::Entity::Invalid()),
    dropPoint(Math::vec3(0, 0, 0)),
    targetWidth(0),
    targetHeight(0)
{
    this->name = "viewport";
}

//------------------------------------------------------------------------------
/**
*/
ViewportPanel::~ViewportPanel()
{
    // A drop that was in progress when the panel went away has a macro nothing else can close, and
    // the instantiate would stay as an entry the author never committed. The core releases its
    // panels before it discards the scenes, so the command manager is still here to finish the
    // macro off
    if (this->core != nullptr)
        this->AbortDrop();
}

//------------------------------------------------------------------------------
/**
    The target is made here rather than at the first draw, because the panel has to have something
    to show before the canvas has ever been laid out.
*/
bool
ViewportPanel::OnSetup()
{
    if (this->OnTarget(InitialTargetWidth, InitialTargetHeight) == 0)
        return false;

    Editor::EditorCommandSystem& commands = this->core->GetCommands();
    commands.Register("view", "view [scene|game|lighting|rendering] - the viewport view mode",
        Util::Delegate<void(const Util::Array<Util::String>&)>::FromMethod<ViewportPanel, &ViewportPanel::CommandView>(this));
    commands.Register("fov", "fov [degrees] - print or set the viewport field of view",
        Util::Delegate<void(const Util::Array<Util::String>&)>::FromMethod<ViewportPanel, &ViewportPanel::CommandFov>(this));
    commands.Register("projection", "projection [perspective|orthographic] - print or set the viewport projection",
        Util::Delegate<void(const Util::Array<Util::String>&)>::FromMethod<ViewportPanel, &ViewportPanel::CommandProjection>(this));
    commands.Register("look", "look <top|bottom|left|right|front|back> - look at the pivot from one side",
        Util::Delegate<void(const Util::Array<Util::String>&)>::FromMethod<ViewportPanel, &ViewportPanel::CommandLook>(this));
    commands.Register("camera", "camera [x y z tx ty tz] - print the camera or put it at x y z looking at tx ty tz",
        Util::Delegate<void(const Util::Array<Util::String>&)>::FromMethod<ViewportPanel, &ViewportPanel::CommandCamera>(this));
    commands.Register("campos", "campos x y z - put the viewport camera at x y z, keeping the way it looks",
        Util::Delegate<void(const Util::Array<Util::String>&)>::FromMethod<ViewportPanel, &ViewportPanel::CommandCamPos>(this));
    commands.Register("lookat", "lookat <entity|x y z> [up x y z] - turn the camera in place to look at an entity or a point. The up axis is 0 1 0 unless given",
        Util::Delegate<void(const Util::Array<Util::String>&)>::FromMethod<ViewportPanel, &ViewportPanel::CommandLookAt>(this));
    commands.Register("lookdir", "lookdir x y z [up x y z] - turn the camera in place to look along a direction. The up axis is 0 1 0 unless given",
        Util::Delegate<void(const Util::Array<Util::String>&)>::FromMethod<ViewportPanel, &ViewportPanel::CommandLookDir>(this));
    commands.Register("speed", "speed [units per second] - print or set the viewport move speed",
        Util::Delegate<void(const Util::Array<Util::String>&)>::FromMethod<ViewportPanel, &ViewportPanel::CommandSpeed>(this));
    commands.Register("focus", "focus the camera on the selection. warp puts it at the focus at once instead of gliding there",
        Util::Delegate<void(const Util::Array<Util::String>&)>::FromMethod<ViewportPanel, &ViewportPanel::CommandFocus>(this));
    commands.Register("reset", "reset the viewport camera",
        Util::Delegate<void(const Util::Array<Util::String>&)>::FromMethod<ViewportPanel, &ViewportPanel::CommandReset>(this));

    this->core->GetKeybinds().Register("view.reset", Input::Key::Home, Input::Modifier::NoModifier, "reset");
    this->core->GetKeybinds().Register("view.focus", Input::Key::F, Input::Modifier::NoModifier, "focus");
    // F2 is the outline's rename key, so the view modes are on the function keys after it
    this->core->GetKeybinds().Register("view.scene", Input::Key::F3, Input::Modifier::NoModifier, "view scene", false);
    this->core->GetKeybinds().Register("view.game", Input::Key::F4, Input::Modifier::NoModifier, "view game", false);

    ed_focus_game_on_play = Core::CVarCreate(Core::CVarType::CVar_Int, "ed_focus_game_on_play", "1",
        "Switch the viewport to game view when play starts");
    ed_camera_alt_navigation = Core::CVarCreate(Core::CVarType::CVar_Int, "ed_camera_alt_navigation", "1",
        "Alt with the left, middle or right button tumbles, tracks or dollies the viewport camera, the way Maya does");

    return true;
}

//------------------------------------------------------------------------------
/**
    A closed panel never draws, so this is where the render side is told the canvas is not being
    used. Otherwise it keeps drawing into a target that is not shown.
*/
bool
ViewportPanel::BeginWindow()
{
    // The transition is read here rather than in Draw, because a collapsed panel does not draw but its
    // mode still has to follow play
    const bool moved = this->OnPlayTransition();

    if (!this->open && this->IsDropping())
        this->AbortDrop();

    // The core only calls EndWindow for an open panel, so the padding is pushed for an open one only.
    // Pushed for a closed panel it is never popped and leaks into the next window
    if (this->open)
    {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    }
    if (!EditorPanel::BeginWindow())
    {
        // A closed panel does not draw, so a drag that was held when it closed has no frame to
        // read its release on and keeps the cursor locked. It lets go here instead
        if (this->cameraButton >= 0)
        {
            this->cameraButton = -1;
            this->core->SetCameraCapture(false);
            this->OnLockMouse(false);
        }

        this->OnCanvasClosed();
        return false;
    }

    // The frame the panel moves to game view is also the frame it takes the keyboard on, because the
    // keys the panel no longer reads are the game's. Without the focus they stay with whichever panel
    // has it
    if (moved)
        ImGui::SetWindowFocus();

    return true;
}

//------------------------------------------------------------------------------
/**
*/
void
ViewportPanel::EndWindow()
{
    EditorPanel::EndWindow();
    ImGui::PopStyleVar();
}

//------------------------------------------------------------------------------
/**
*/
void
ViewportPanel::Draw()
{
    // The view belongs to the scene, so this is the camera of whichever tab is showing
    Editor::EditorCamera& cam = this->core->GetScene()->GetCamera();

    ImGuiStyle& style = ImGui::GetStyle();

    // The window has no padding because of the canvas, so the header and the overlay line get their
    // own margin
    // The content starts below the tab bar when the window is docked, and the tab bar is inside the
    // window, so the margin is measured from where the content starts rather than from the window's
    // corner. From the corner the header was drawn under the tab bar, out of sight
    const float margin = style.FramePadding.x;
    const ImVec2 contentStart = ImGui::GetCursorStartPos();
    ImGui::SetCursorPos(ImVec2(contentStart.x + margin, contentStart.y + margin));

    float xStart = ImGui::GetCursorPosX();
    float avail = ImGui::GetContentRegionAvail().x - margin;

    ImGui::Text("VIEWPORT");

    ImGui::SameLine();
    this->DrawViewMenu();

    ImGui::SameLine();

    // The view modes, right aligned on the same row as the title. Same styling as the console's
    // filter tabs
    const int modes[4] = { ViewScene, ViewGame, ViewLighting, ViewRendering };
    const char* names[4] = { "Scene ", "Game ", "Lighting ", "Rendering" };

    float size = 0;
    for (int i = 0; i < 4; i++)
    {
        size += ImGui::CalcTextSize(names[i]).x;
    }

    // The spacing between the buttons
    size += style.ItemSpacing.x * 3.0f;

    float off = avail - size;
    if (off > 0.0f)
        ImGui::SetCursorPosX(xStart + off);

    for (int i = 0; i < 4; i++)
    {
        if (this->viewMode == modes[i])
        {
            ImGui::PushStyleColor(ImGuiCol_Text, Editor::ColorFromHex(Editor::PaletteAccent));
            ImGui::Text(names[i]);
            ImGui::PopStyleColor();
        }
        else
        {
            ImGui::TextDisabled(names[i]);
            if (ImGui::IsItemHovered())
            {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            }
            if (ImGui::IsItemClicked())
                this->SetViewMode(modes[i]);
        }

        if (i < 3)
            ImGui::SameLine();
    }

    // The overlay line is the footer, and the canvas gets the space between the header and it
    const ImVec2 region = ImGui::GetContentRegionAvail();
    const float footer = ImGui::GetFrameHeightWithSpacing();
    const ImVec2 canvas(region.x, region.y - footer);

    // The target is sized in physical pixels, because that is the resolution the scene is rendered
    // at. ImGui works in window coordinates, so the framebuffer scale is what turns one into the
    // other
    const ImVec2 density = ImGui::GetIO().DisplayFramebufferScale;
    const int width = (int)(canvas.x * density.x);
    const int height = (int)(canvas.y * density.y);

    if (canvas.x <= 0.0f || canvas.y <= 0.0f || width <= 0 || height <= 0)
        return;

    // The canvas is flush with the window, so the cursor goes back to the left edge
    ImGui::SetCursorPosX(0.0f);

    const ImTextureID id = this->OnTarget(width, height);
    if (id == 0)
        return;

    // The size the render side has now, which is what the status bar shows
    this->targetWidth = width;
    this->targetHeight = height;

    // The projection follows the canvas, not the window, so the scene is not stretched inside the
    // panel
    const float aspect = float(width) / float(height);

    // Scene mode draws with the panel's camera. Game mode draws with the game's, which the render side
    // answers for. A scene with no game camera keeps the panel's own view, and the overlay says so
    Math::mat4 view = cam.view;
    Math::mat4 projection = Math::perspfovrh(Math::deg2rad(this->fieldOfView), aspect, 0.01f, 1000.0f);
    if (this->orthographic)
    {
        // the height the field of view shows at the pivot, so switching keeps what is framed there
        const float height = 2.0f * cam.distance * Math::tan(Math::deg2rad(this->fieldOfView) * 0.5f);
        projection = Math::orthorh(height * aspect, height, 0.01f, 1000.0f);
    }

    if (this->viewMode == ViewGame)
    {
        Game::Entity camera = Game::Entity::Invalid();
        if (!this->OnGameView(camera, view, projection, aspect))
            camera = Game::Entity::Invalid();

        // The name is a lookup through the scene's records, so it is read again only when a different
        // camera becomes the active one
        if (camera != this->gameCamera)
        {
            this->gameCamera = camera;
            this->gameCameraName = "";
            if (camera != Game::Entity::Invalid())
            {
                Editor::Scene* scene = this->core->GetScene();
                this->gameCameraName = scene->GetEditable(scene->ToEditorEntity(camera)).name;
            }
        }
    }

    ImGui::Image(id, canvas);

    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 min = ImGui::GetItemRectMin();
    const ImVec2 max = ImGui::GetItemRectMax();
    this->dragAnchor = Math::vec2((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);

    // The world basis in the top right corner of the canvas. It goes after the image, because the
    // draw list is ordered by the calls made in the frame and the canvas would cover it. Game view is
    // the game's view, so the editor draws nothing over its canvas
    if (this->viewMode != ViewGame)
        Editor::AxisIndicator::Draw(view);

    const bool rightClicked = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right);
    const bool middleClicked = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle);

    // Alt with a button is the Maya scheme. With alt the left button belongs to the camera too,
    // which is why it is only read while alt is down
    const bool altNavigation = ed_camera_alt_navigation != nullptr && Core::CVarReadInt(ed_camera_alt_navigation) > 0;
    const bool altDown = altNavigation && (ImGui::IsKeyDown(ImGuiKey_LeftAlt) || ImGui::IsKeyDown(ImGuiKey_RightAlt));
    const bool altLeftClicked = altDown && hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);

    // A camera drag does not need focus, because neither a right nor a middle click focuses a
    // window in ImGui. Without this the drag would only work in a panel that a left click had
    // already focused. Game view does not take the drag, because the view it shows is the game's and
    // not one the panel can turn
    if (this->viewMode != ViewGame && this->cameraButton < 0 && (rightClicked || middleClicked || altLeftClicked))
    {
        // The cursor is hidden and locked while the drag runs, so it does not stop at the edge of
        // the window
        if (altLeftClicked)
            this->cameraButton = ImGuiMouseButton_Left;
        else
            this->cameraButton = rightClicked ? ImGuiMouseButton_Right : ImGuiMouseButton_Middle;
        this->cameraAlt = altDown;

        // The handles read the left press from ImGui themselves, and they leave a press alone
        // while an item is active. Claiming one for this frame keeps a handle under the cursor from
        // taking the press the camera took. ImGui lets go of it on the next frame by itself
        if (altLeftClicked)
            ImGui::SetActiveID(ImGui::GetID("##cameradrag"), ImGui::GetCurrentWindow());

        // ImGui's keyboard navigation reads a press and release of alt as a toggle to the menu
        // layer, and a mouse drag in between does not cancel it. Owning alt until it is let go is
        // what does, so an alt gesture ends where it began
        if (this->cameraAlt)
        {
            const ImGuiID owner = ImGui::GetID("##cameradrag");
            ImGui::SetKeyOwner(ImGuiKey_LeftAlt, owner, ImGuiInputFlags_LockUntilRelease);
            ImGui::SetKeyOwner(ImGuiKey_RightAlt, owner, ImGuiInputFlags_LockUntilRelease);
        }

        this->core->SetCameraCapture(true);
        this->OnLockMouse(true);
        this->CenterMouse();
        ImGui::SetWindowFocus();
    }

    if (this->cameraButton >= 0)
    {
        // Escape lets go of the camera rather than running the tool chain on a frame the camera
        // drag owns the cursor on
        if (!ImGui::IsMouseDown(this->cameraButton) || ImGui::IsKeyPressed(ImGuiKey_Escape))
        {
            this->cameraButton = -1;
            this->core->SetCameraCapture(false);
            this->OnLockMouse(false);
        }
        else
        {
            // While the cursor is locked ImGui reports no position for it, so the movement comes
            // from the render side instead. What the movement does is the button's: the right
            // button turns in place, the middle button swings the camera around the pivot, and the
            // middle button with shift slides the view. Shift is read on the frame rather than
            // remembered from the press, so it can go down in the middle of a drag and take the
            // gesture over
            const Math::vec2 delta = this->OnMouseDelta();

            if (this->cameraAlt)
            {
                // Maya: the left button tumbles, the middle button tracks, and the right button
                // dollies, in when the cursor goes left or down
                if (this->cameraButton == ImGuiMouseButton_Left)
                    this->pendingInput.orbit = {-delta.x, -delta.y};
                else if (this->cameraButton == ImGuiMouseButton_Middle)
                    this->pendingInput.pan = delta;
                else
                {
                    const float distance = this->core->GetScene()->GetCamera().distance;
                    this->pendingInput.dolly += (delta.y - delta.x) * DollySpeed * distance;
                }
            }
            else if (this->cameraButton == ImGuiMouseButton_Right)
                this->pendingInput.look = delta;
            else if (ImGui::IsKeyDown(ImGuiKey_LeftShift) || ImGui::IsKeyDown(ImGuiKey_RightShift))
                this->pendingInput.pan = delta;
            else
                this->pendingInput.orbit = {-delta.x, -delta.y};

            this->CenterMouse();
        }
    }

    // The wheel changes the distance from the camera to the point it orbits around. It is read on
    // the canvas whatever the panel's focus is, because scrolling is not a key the panel has to
    // own: the cursor being over the canvas is the whole condition. While a camera drag holds the
    // cursor ImGui reports no position for it, so the drag that began over the canvas stands in for
    // the hover
    const bool wheelOnCanvas = (hovered || this->cameraButton >= 0) && this->viewMode != ViewGame;
    if (wheelOnCanvas)
    {
        const float wheel = ImGui::GetIO().MouseWheel;
        if (wheel != 0.0f)
            this->pendingInput.zoom += wheel * ZoomSpeed;
    }

    // The tools read the canvas the way the panel does, through a view filled in here. The camera
    // drag owns the cursor, so a tool only sees the canvas while that drag is not running, and
    // escape is only a tool key while this panel has the keyboard.

    // The tools are read in three places below: the frame the view is filled with, the drop's
    // placement, and the handle pass that draws and reads this frame's drag
    Editor::ToolContext* tools = this->core->GetTools();

    Editor::ToolView toolView;
    toolView.canvasMin = Math::vec2(min.x, min.y);
    toolView.canvasSize = Math::vec2(canvas.x, canvas.y);
    toolView.view = view;
    toolView.projection = projection;
    toolView.frame = tools->GetFrame();
    toolView.hovered = hovered;
    // Escape is a tool key only outside a camera drag: under the drag it is the drag's own, and it
    // was already taken above
    toolView.escape = this->focused && this->cameraButton < 0 && ImGui::IsKeyPressed(ImGuiKey_Escape);
    toolView.ctrl = ImGui::IsKeyDown(ImGuiKey_LeftCtrl) || ImGui::IsKeyDown(ImGuiKey_RightCtrl);
    toolView.alt = ImGui::IsKeyDown(ImGuiKey_LeftAlt);
    toolView.shift = ImGui::IsKeyDown(ImGuiKey_LeftShift) || ImGui::IsKeyDown(ImGuiKey_RightShift);

    const ImVec2& mousePos = ImGui::GetIO().MousePos;
    toolView.mouse = Math::vec2(mousePos.x, mousePos.y);
    if (this->cameraButton < 0)
    {
        // The viewport's mouse state follows one gesture that started over the canvas, the way the
        // old viewport's mouse capture did. A press that began in another panel is never seen by
        // the tools, so clicking the outliner cannot clear the selection and cannot start a drag
        const bool gameOwnsCanvas = this->viewMode == ViewGame;
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            this->mouseDownOnCanvas = hovered && !gameOwnsCanvas;

        toolView.pressed = !gameOwnsCanvas && hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        // Game view is a viewer: the click belongs to the game, nothing is held, so a drag cannot
        // arm and the tools cannot move the scene while the game is running
        toolView.held = !gameOwnsCanvas && this->mouseDownOnCanvas && ImGui::IsMouseDown(ImGuiMouseButton_Left);
        toolView.released = !gameOwnsCanvas && this->mouseDownOnCanvas && ImGui::IsMouseReleased(ImGuiMouseButton_Left);

        // a button that is up is not holding any gesture, seen on the canvas or not
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
            this->mouseDownOnCanvas = false;
    }

    // Read outside the block above: the tool needs the right click on the same frame the camera
    // drag takes the cursor, otherwise the cancel is swallowed by the drag
    toolView.rightPressed = rightClicked;

    // A file from the file browser or an asset from the asset browser turns into entities here.
    // ImGui copies the payload into its own buffer and holds it for the whole drag, so the path is
    // read fresh every frame and only the fact that a drop is in progress has to survive between them
    const bool overCanvas = ImGui::BeginDragDropTarget();
    if (overCanvas)
    {
        ImGui::PushStyleColor(ImGuiCol_DragDropTargetBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

        const ImGuiPayload* payload = ImGui::GetDragDropPayload();
        const char* payloadType = nullptr;
        if (payload != nullptr && payload->IsDataType(Editor::FileDragPayload))
            payloadType = Editor::FileDragPayload;
        else if (payload != nullptr && payload->IsDataType(Editor::AssetDragPayload))
            payloadType = Editor::AssetDragPayload;
        if (payloadType != nullptr)
        {
            const ImVec2 mouse = ImGui::GetMousePos();
            Math::line ray;
            Math::point onPlane;
            Math::plane ground(Math::point(0.0f, 0.0f, 0.0f), Math::vector(0.0f, 1.0f, 0.0f));
            if (toolView.CanvasRay(Math::vec2(mouse.x, mouse.y), ray) && ground.intersect(ray, onPlane))
            {
                // The grid the author is dropping across is the lattice the placement comes to rest
                // on, so a file let go of over the canvas lands on its lines the way a dragged
                // entity does
                Math::vec3 point(onPlane.x, onPlane.y, onPlane.z);
                if (tools->SnapsToGrid())
                    point = tools->SnapToGrid(point);

                if (this->IsDropping())
                    this->PreviewDrop(point);
                else if (payloadType == Editor::FileDragPayload)
                    this->BeginFileDrop((const char*)payload->Data, point);
                else
                    this->BeginAssetDrop(IO::Path::Parse((const char*)payload->Data), point);
            }

            // The point the commit writes is the one stored, because a release on a frame where the
            // ray does not reach the ground plane has no point of its own. An asset nothing is made
            // of is not taken, so the browser it came from sees the drop go nowhere
            if (this->IsDropping() && ImGui::AcceptDragDropPayload(payloadType) != nullptr)
                this->CommitDrop();
        }

        ImGui::PopStyleColor();
        ImGui::EndDragDropTarget();
    }

    // The preview instantiation belongs to the canvas. A drag that wanders off it, onto an outline
    // row or anywhere else, takes the instantiation back right away
    if (!overCanvas && this->IsDropping() && ImGui::GetDragDropPayload() != nullptr)
        this->AbortDrop();

    if (this->IsDropping() && ImGui::GetDragDropPayload() == nullptr)
        this->AbortDrop();

    // The tool's lines get queued here and go into the canvas when this frame renders. The handle
    // widget is an immediate ImGui control, so its pass both draws and reads this frame's drag, and
    // the tools act on what it reported right after. Game view draws nothing on the canvas and reads no
    // drag, so only the pick pass runs
    if (this->viewMode != ViewGame)
    {
        ImGuizmo::BeginFrame();
        tools->DrawView(toolView);

        // A feature that holds the canvas' clicks for a while, like one placing points, comes after
        // the handles, so a handle keeps the press it took, and before the tools, which skip a frame
        // it took the way they skip one a handle took
        if (Editor::EditorFeatureRegistry::OfferViewportInput(toolView))
            toolView.gizmoUsed = true;
    }

    tools->UpdateView(toolView);

    ImGui::SetCursorPosX(margin);

    // The snapping is worth a word on this line, because whether a drag lands on something or goes
    // where the cursor puts it is exactly what an author is asking the canvas while they place.
    // Ctrl turns the sources the other way for as long as it is held, so the line answers for the
    // hold and says so
    const bool invertSnap = ImGui::GetIO().KeyCtrl;

    // The handle the drag is on. The status line is where the author looks to see which thing the drag
    // is moving
    Util::String handle;
    if (Gizmo::IsDragging())
        handle.Format("   %s", Gizmo::ActiveGizmoName().AsCharPtr());

    Util::String overlay;
    if (this->viewMode == ViewGame)
    {
        // A viewer has no gizmo to name, so the line says which camera it is looking through instead
        if (this->gameCamera == Game::Entity::Invalid())
            overlay.Format("Game   no camera   %.0f fps", ImGui::GetIO().Framerate);
        else
            overlay.Format("Game   %s   %.0f fps", this->gameCameraName.AsCharPtr(), ImGui::GetIO().Framerate);
    }
    else if (tools->SnapsToGrid() || tools->SnapsToIncrements() || invertSnap)
        overlay.Format("Viewport   %s gizmo%s   snap %s%s   %.0f fps", tools->FrameName(tools->GetFrame()),
            handle.AsCharPtr(), tools->SnapSourceName(invertSnap), invertSnap ? " (ctrl)" : "", ImGui::GetIO().Framerate);
    else
        overlay.Format("Viewport   %s gizmo%s   %.0f fps", tools->FrameName(tools->GetFrame()),
            handle.AsCharPtr(), ImGui::GetIO().Framerate);
    ImGui::TextUnformatted(overlay.AsCharPtr());

    const Game::TimeSource* time = Game::Time::GetTimeSource(TIMESOURCE_GAMEPLAY);

    // The keys are only read when the panel can navigate, but the input is gathered on every frame
    // regardless, because whatever the drag or the wheel put into pendingInput has to be consumed
    // in a panel that is not focused too, otherwise it would build up frame after frame. The camera
    // is driven on every frame the panel draws regardless: a focus can be started from a panel that
    // does not have the keyboard, and the frames the feedback loop takes to get there are drawn
    // here
    Editor::EditorCameraInput input = this->GatherInput();

    // Game view does not move the panel's camera, because the view it shows is the game's. The camera
    // stays where the author left it for when the panel comes back to scene mode
    if (this->viewMode != ViewGame)
        cam.Update(input, (float)time->frameTime);

    // The render side draws with the view this frame's state produced. The render happens after the
    // panels have drawn, so this is the frame the image shows
    this->OnRender(view, projection);
}

//------------------------------------------------------------------------------
/**
*/
void
ViewportPanel::OnFocus(bool focused)
{
    this->focused = focused;

    // The keys are read from ImGui, which stops reporting them when the window loses focus, so a
    // key that was held while the focus moved would otherwise stay in the input
    if (!focused && this->cameraButton < 0)
        this->pendingInput = Editor::EditorCameraInput();

    this->UpdateGameInputOwnership();
}

//------------------------------------------------------------------------------
/**
*/
void
ViewportPanel::UpdateGameInputOwnership()
{
    if (ui_game_takes_input == nullptr)
        ui_game_takes_input = Core::CVarGet("ui_game_takes_input");
    if (ui_game_takes_input == nullptr)
        return;

    const bool takes = this->focused && this->viewMode == ViewGame &&
        this->core->GetScene().isvalid() && this->core->GetScene()->IsPlaying();
    Core::CVarWriteInt(ui_game_takes_input, takes ? 1 : 0);
}

//------------------------------------------------------------------------------
/**
    ImGui works in window coordinates and the warp takes window coordinates, so the anchor is used
    as it is. Re-centering every frame is what keeps the reported position inside the canvas, which
    is what keeps the panel owning the input while the cursor is locked.

    It goes through the render side rather than straight to the window, because the warp is reported
    as a cursor movement and would otherwise be read as the user moving the mouse.
*/
void
ViewportPanel::CenterMouse()
{
    this->OnWarpMouse(this->dragAnchor);
}

//------------------------------------------------------------------------------
/**
*/
bool
ViewportPanel::CanNavigate() const
{
    // Game view shows the game's camera, so the panel does not move it: the keys belong to the game.
    // Scene mode navigates when the panel has focus. The camera drag is not part of this, because
    // neither a right nor a middle click focuses a window
    return this->viewMode != ViewGame && this->focused;
}

//------------------------------------------------------------------------------
/**
    The keys are read from ImGui rather than from the input server, because the input server does
    not get them while ImGui owns the keyboard.
*/
Editor::EditorCameraInput
ViewportPanel::GatherInput()
{
    Editor::EditorCameraInput input = this->pendingInput;

    if (this->CanNavigate() && this->cameraButton >= 0)
    {
        const float speed = this->moveSpeed * (ImGui::IsKeyDown(ImGuiKey_LeftShift) ? ShiftSpeedFactor : 1.0f);

        if (ImGui::IsKeyDown(ImGuiKey_W))
            input.moveDir.z -= speed;
        if (ImGui::IsKeyDown(ImGuiKey_S))
            input.moveDir.z += speed;
        if (ImGui::IsKeyDown(ImGuiKey_A))
            input.moveDir.x -= speed;
        if (ImGui::IsKeyDown(ImGuiKey_D))
            input.moveDir.x += speed;
    }

    this->pendingInput = Editor::EditorCameraInput();
    return input;
}

//------------------------------------------------------------------------------
/**
*/
void
ViewportPanel::SetViewMode(int mode)
{
    if (mode == this->viewMode)
        return;

    this->viewMode = mode;
    this->UpdateGameInputOwnership();
}

//------------------------------------------------------------------------------
/**
*/
void
ViewportPanel::CommandProjection(const Util::Array<Util::String>& args)
{
    if (!args.IsEmpty())
    {
        if (args[0] == "perspective")
            this->orthographic = false;
        else if (args[0] == "orthographic")
            this->orthographic = true;
        else
        {
            this->core->Log(Editor::LogMessageType::N_WARNING, "projection is perspective or orthographic");
            return;
        }
    }
    this->core->Log(Editor::LogMessageType::N_SYSTEM, Util::Format("projection is %s", this->orthographic ? "orthographic" : "perspective"));
}

//------------------------------------------------------------------------------
/**
*/
void
ViewportPanel::CommandLook(const Util::Array<Util::String>& args)
{
    static const char* names[6] = { "top", "bottom", "left", "right", "front", "back" };
    static const Math::vec3 directions[6] = { Math::vec3(0, 1, 0), Math::vec3(0, -1, 0), Math::vec3(-1, 0, 0), Math::vec3(1, 0, 0), Math::vec3(0, 0, 1), Math::vec3(0, 0, -1) };
    for (int i = 0; i < 6 && !args.IsEmpty(); i++)
    {
        if (args[0] == names[i])
        {
            Editor::EditorCamera& cam = this->core->GetScene()->GetCamera();
            cam.LookFrom(directions[i]);
            const Math::vec3 p = cam.position;
            this->core->Log(Editor::LogMessageType::N_SYSTEM, Util::Format("looking from the %s, camera at %.2f %.2f %.2f", names[i], p.x, p.y, p.z));
            return;
        }
    }
    this->core->Log(Editor::LogMessageType::N_WARNING, "look takes top, bottom, left, right, front or back");
}

//------------------------------------------------------------------------------
/**
*/
void
ViewportPanel::CommandCamera(const Util::Array<Util::String>& args)
{
    Editor::EditorCamera& cam = this->core->GetScene()->GetCamera();
    if (args.IsEmpty())
    {
        const Math::vec3 p = cam.position;
        const Math::vec3 at = cam.position - cam.forward * cam.distance;
        this->core->Log(Editor::LogMessageType::N_SYSTEM, Util::Format("camera at %.3f %.3f %.3f looking at %.3f %.3f %.3f", p.x, p.y, p.z, at.x, at.y, at.z));
        return;
    }
    if (args.Size() != 6)
    {
        this->core->Log(Editor::LogMessageType::N_WARNING, "camera takes no arguments or x y z tx ty tz");
        return;
    }

    const Math::vec3 from(args[0].AsFloat(), args[1].AsFloat(), args[2].AsFloat());
    const Math::vec3 at(args[3].AsFloat(), args[4].AsFloat(), args[5].AsFloat());
    if (Math::length(from - at) <= 0.0f)
    {
        this->core->Log(Editor::LogMessageType::N_WARNING, "camera needs a point to look at that is not where it stands");
        return;
    }
    cam.LookAt(from, at);
}

//------------------------------------------------------------------------------
/**
*/
void
ViewportPanel::CommandCamPos(const Util::Array<Util::String>& args)
{
    if (args.Size() != 3 || !IsPointAt(args, 0))
    {
        this->core->Log(Editor::LogMessageType::N_WARNING, "campos takes x y z");
        return;
    }

    const Math::vec3 pos = PointAt(args, 0);
    this->core->GetScene()->GetCamera().SetPosition(pos);

    this->core->Log(Editor::LogMessageType::N_SYSTEM, Util::Format("camera at %.3f %.3f %.3f", pos.x, pos.y, pos.z));
}

//------------------------------------------------------------------------------
/**
*/
void
ViewportPanel::CommandLookAt(const Util::Array<Util::String>& args)
{
    Editor::Scene* scene = this->core->GetScene();
    Editor::EditorCamera& cam = scene->GetCamera();

    if (args.IsEmpty())
    {
        this->core->Log(Editor::LogMessageType::N_WARNING, "lookat takes an entity name or x y z, and an optional up x y z");
        return;
    }

    Math::vec3 point;
    IndexT given = 3;
    Util::String what;
    if (IsPointAt(args, 0))
    {
        point = PointAt(args, 0);
        what.Format("point %.3f %.3f %.3f", point.x, point.y, point.z);
    }
    else
    {
        given = 1;
        const Game::Entity entity = FindEntity(scene, args[0]);
        if (entity == Game::Entity::Invalid())
        {
            this->core->Log(Editor::LogMessageType::N_WARNING, Util::String("No entity with name ") + args[0]);
            return;
        }

        Math::bbox box;
        if (!Editor::ToolContext::WorldBounds(scene, entity, box))
        {
            this->core->Log(Editor::LogMessageType::N_WARNING, Util::String("Entity ") + args[0] + " has no bounds to look at");
            return;
        }

        point = box.center().vec;
        what = scene->GetEditable(entity).name;
    }

    Math::vec3 up(0, 1, 0);
    if (args.Size() > given)
    {
        if (!IsPointAt(args, given))
        {
            this->core->Log(Editor::LogMessageType::N_WARNING, "lookat's up axis takes x y z");
            return;
        }
        up = PointAt(args, given);
        if (Math::lengthsq(up) == 0.0f)
        {
            this->core->Log(Editor::LogMessageType::N_WARNING, "lookat's up axis cannot be a zero vector");
            return;
        }
    }

    if (Math::lengthsq(cam.position - point) == 0.0f)
    {
        this->core->Log(Editor::LogMessageType::N_WARNING, "lookat needs a point the camera is not standing on");
        return;
    }

    cam.TurnTo(point, up);
    this->core->Log(Editor::LogMessageType::N_SYSTEM, Util::String("Looking at ") + what);
}

//------------------------------------------------------------------------------
/**
*/
void
ViewportPanel::CommandLookDir(const Util::Array<Util::String>& args)
{
    if (!IsPointAt(args, 0))
    {
        this->core->Log(Editor::LogMessageType::N_WARNING, "lookdir takes x y z, and an optional up x y z");
        return;
    }

    const Math::vec3 dir = PointAt(args, 0);
    if (Math::lengthsq(dir) == 0.0f)
    {
        this->core->Log(Editor::LogMessageType::N_WARNING, "lookdir needs a direction that is not zero");
        return;
    }

    Math::vec3 up(0, 1, 0);
    if (args.Size() > 3)
    {
        if (!IsPointAt(args, 3))
        {
            this->core->Log(Editor::LogMessageType::N_WARNING, "lookdir's up axis takes x y z");
            return;
        }
        up = PointAt(args, 3);
        if (Math::lengthsq(up) == 0.0f)
        {
            this->core->Log(Editor::LogMessageType::N_WARNING, "lookdir's up axis cannot be a zero vector");
            return;
        }
    }

    this->core->GetScene()->GetCamera().TurnAlong(dir, up);
    this->core->Log(Editor::LogMessageType::N_SYSTEM, Util::Format("Looking along %.3f %.3f %.3f", dir.x, dir.y, dir.z));
}

//------------------------------------------------------------------------------
/**
*/
const char*
ViewportPanel::GetViewModeName() const
{
    return this->ViewModeName(this->viewMode);
}

//------------------------------------------------------------------------------
/**
    How the canvas looks at the scene. The render side adds how it draws it, the shading and the
    camera effects, through the registry
*/
void
ViewportPanel::DrawViewMenu()
{
    if (ImGui::SmallButton("View"))
        ImGui::OpenPopup("##viewmenu");
    ImGui::SetItemTooltip("Projection, snap views and how the canvas is drawn");
    if (!ImGui::BeginPopup("##viewmenu"))
        return;

    ImGui::SeparatorText("Projection");
    if (ImGui::RadioButton("Perspective", !this->orthographic))
        this->orthographic = false;
    ImGui::SameLine();
    if (ImGui::RadioButton("Orthographic", this->orthographic))
        this->orthographic = true;
    ImGui::SetNextItemWidth(180.0f);
    ImGui::SliderFloat("Field of view", &this->fieldOfView, 10.0f, 150.0f, "%.0f deg");
    if (this->orthographic)
        ImGui::SetItemTooltip("Orthographic shows what the field of view shows at the pivot, the wheel zooms");

    ImGui::SeparatorText("Navigation");
    if (ed_camera_alt_navigation != nullptr)
    {
        bool alt = Core::CVarReadInt(ed_camera_alt_navigation) > 0;
        if (ImGui::Checkbox("Alt navigation (Maya)", &alt))
            Core::CVarWriteInt(ed_camera_alt_navigation, alt ? 1 : 0);
        ImGui::SetItemTooltip("Alt + left tumbles, alt + middle tracks, alt + right dollies");
    }

    ImGui::SeparatorText("Selection");
    Core::CVar* hoverOutline = Core::CVarGet("ed_hover_outline");
    if (hoverOutline != nullptr)
    {
        bool outline = Core::CVarReadInt(hoverOutline) > 0;
        if (ImGui::Checkbox("Hover outline", &outline))
        {
            Core::CVarWriteInt(hoverOutline, outline ? 1 : 0);
        }
        ImGui::SetItemTooltip("Outlines the entity under the mouse, turning it off saves time in big levels");
    }

    ImGui::SeparatorText("Look from");
    Editor::EditorCamera& cam = this->core->GetScene()->GetCamera();
    struct Side { const char* name; Math::vec3 direction; };
    static const Side sides[6] =
    {
        { "Top", Math::vec3(0, 1, 0) }, { "Front", Math::vec3(0, 0, 1) }, { "Right", Math::vec3(1, 0, 0) },
        { "Bottom", Math::vec3(0, -1, 0) }, { "Back", Math::vec3(0, 0, -1) }, { "Left", Math::vec3(-1, 0, 0) },
    };
    for (int i = 0; i < 6; i++)
    {
        if (i % 3 != 0)
            ImGui::SameLine();
        if (ImGui::Button(sides[i].name, ImVec2(60.0f, 0.0f)))
            cam.LookFrom(sides[i].direction);
    }

    // what the render side draws the canvas with
    Editor::EditorFeatureRegistry::DrawViewportSettings(this->ViewModeName(this->viewMode));
    ImGui::EndPopup();
}

//------------------------------------------------------------------------------
/**
*/
const char*
ViewportPanel::ViewModeName(int mode) const
{
    switch (mode)
    {
    case ViewGame:
        return "game";
    case ViewLighting:
        return "lighting";
    case ViewRendering:
        return "rendering";
    default:
        break;
    }
    return "scene";
}

//------------------------------------------------------------------------------
/**
*/
bool
ViewportPanel::OnPlayTransition()
{
    const bool playing = this->core->GetScene()->IsPlaying();
    if (playing == this->wasPlaying)
        return false;

    this->wasPlaying = playing;

    this->UpdateGameInputOwnership();

    if (!playing && this->cameraButton < 0)
    {
        // A game can take the cursor for itself while it runs and leave it taken when it goes
        // away, because the sim world it ran in is thrown away rather than shut down. The editor
        // takes the cursor back on the frame play stops, so the author can use the panels again.
        // A camera drag this panel is holding is the one lock this must not break, and that
        // releases the cursor when its button is let go
        this->OnLockMouse(false);
    }

    if (ed_focus_game_on_play == nullptr || Core::CVarReadInt(ed_focus_game_on_play) <= 0)
        return false;

    if (playing)
    {
        this->autoViewMode = this->viewMode;
        this->SetViewMode(ViewGame);
        return true;
    }

    if (this->autoViewMode >= 0)
    {
        this->SetViewMode(this->autoViewMode);
        this->autoViewMode = -1;
        return true;
    }

    return false;
}

//------------------------------------------------------------------------------
/**
*/
int
ViewportPanel::TargetWidth() const
{
    return this->targetWidth;
}

//------------------------------------------------------------------------------
/**
*/
int
ViewportPanel::TargetHeight() const
{
    return this->targetHeight;
}

//------------------------------------------------------------------------------
/**
*/
float
ViewportPanel::FieldOfView() const
{
    return this->fieldOfView;
}

//------------------------------------------------------------------------------
/**
*/
void
ViewportPanel::CommandView(const Util::Array<Util::String>& args)
{
    if (args.IsEmpty())
    {
        this->core->Log(Editor::LogMessageType::N_SYSTEM, Util::String("view is ") + this->ViewModeName(this->viewMode));
        return;
    }

    if (args[0] == "game")
        this->SetViewMode(ViewGame);
    else if (args[0] == "lighting")
        this->SetViewMode(ViewLighting);
    else if (args[0] == "rendering")
        this->SetViewMode(ViewRendering);
    else if (args[0] == "scene")
        this->SetViewMode(ViewScene);
    else
        this->core->Log(Editor::LogMessageType::N_WARNING, "view is one of: scene, game, lighting, rendering");
}

//------------------------------------------------------------------------------
/**
*/
void
ViewportPanel::CommandFov(const Util::Array<Util::String>& args)
{
    if (args.IsEmpty())
    {
        Util::String msg;
        msg.Format("fov is %.1f degrees", this->fieldOfView);
        this->core->Log(Editor::LogMessageType::N_SYSTEM, msg);
        return;
    }

    const float fov = args[0].AsFloat();
    if (fov <= 0.0f || fov >= 170.0f)
    {
        this->core->Log(Editor::LogMessageType::N_WARNING, "fov has to be between 0 and 170 degrees");
        return;
    }

    this->fieldOfView = fov;
}

//------------------------------------------------------------------------------
/**
*/
void
ViewportPanel::CommandSpeed(const Util::Array<Util::String>& args)
{
    if (args.IsEmpty())
    {
        Util::String msg;
        msg.Format("speed is %.1f units per second", this->moveSpeed);
        this->core->Log(Editor::LogMessageType::N_SYSTEM, msg);
        return;
    }

    const float speed = args[0].AsFloat();
    if (speed <= 0.0f)
    {
        this->core->Log(Editor::LogMessageType::N_WARNING, "speed has to be greater than 0");
        return;
    }

    this->moveSpeed = speed;
}

//------------------------------------------------------------------------------
/**
*/
void
ViewportPanel::CommandFocus(const Util::Array<Util::String>& args)
{
    // A focus glides by default, which is what a keybind gets. The warp argument is for whoever
    // wants the camera there on this frame rather than the ones after
    bool warp = false;
    if (!args.IsEmpty())
    {
        if (args[0] == "warp")
            warp = true;
        else
        {
            this->core->Log(Editor::LogMessageType::N_WARNING, "focus takes no arguments or warp");
            return;
        }
    }

    Editor::Scene* scene = this->core->GetScene();
    const Util::Array<Game::Entity>& entities = this->core->GetSelection()->GetSelection();
    if (entities.IsEmpty())
    {
        this->core->Log(Editor::LogMessageType::N_WARNING, "focus needs a selection");
        return;
    }

    // The bounds are the ones picking uses, so the focus goes to where the entity is drawn rather
    // than to the origin it was authored with
    Math::bbox bounds;
    Game::Entity first = Game::Entity::Invalid();
    IndexT numBoxes = 0;

    for (IndexT i = 0; i < entities.Size(); i++)
    {
        Math::bbox box;
        if (!Editor::ToolContext::WorldBounds(scene, entities[i], box))
            continue;

        if (numBoxes == 0)
        {
            bounds = box;
            first = entities[i];
        }
        else
            bounds.extend(box);

        numBoxes++;
    }

    if (numBoxes == 0)
    {
        this->core->Log(Editor::LogMessageType::N_WARNING, "nothing in the selection has bounds to focus on");
        return;
    }

    // The half diagonal is the radius of the sphere the box fits in, and the distance that puts
    // that sphere on the edge of the view is the one the camera has to stand back at
    const Math::vec3 center = bounds.center().vec;
    const float radius = Math::length(bounds.extents());
    float distance = radius / Math::sin(Math::deg2rad(this->fieldOfView) * 0.5f) * FocusMargin;
    if (distance < MinFocusDistance)
        distance = MinFocusDistance;

    // A focus is a pivot: the selection becomes the point the camera orbits around, and the camera
    // stands back from it at the distance the framing worked out. The feedback loop is what takes
    // it there over the frames after this one, which is what makes a focus glide rather than land,
    // and warp is the focus that lands
    Editor::EditorCamera& cam = scene->GetCamera();
    cam.SetPivot(center, distance, warp);

    Util::String msg;
    if (numBoxes == 1)
        msg.Format("Focus on %s", scene->GetEditable(first).name.AsCharPtr());
    else
        msg.Format("Focus on %d entities", (int)numBoxes);
    this->core->Log(Editor::LogMessageType::N_SYSTEM, msg);
}

//------------------------------------------------------------------------------
/**
*/
void
ViewportPanel::CommandReset(const Util::Array<Util::String>& args)
{
    (void)args;

    // The camera is the active scene's, so reset only resets the tab that is showing
    this->core->GetScene()->ResetCamera();

    this->fieldOfView = DefaultFieldOfView;
    this->moveSpeed = DefaultMoveSpeed;
    this->core->Log(Editor::LogMessageType::N_SYSTEM, "Viewport camera reset");
}

//------------------------------------------------------------------------------
/**
    A file's command is that drop's state: it is the same one the macro holds, and the panels read
    what it made. The roots are worked out again here each frame rather than kept on the panel,
    because a preview is gone at the start of the next frame and the roots have to be written again
    anyway.
*/
Util::Array<Game::Entity>
ViewportPanel::DropRoots() const
{
    Util::Array<Game::Entity> roots;
    if (!this->dropScene.isvalid())
        return roots;

    Ptr<Editor::Scene> scene = this->dropScene;
    const Game::ComponentId position = Game::GetComponentId<Game::Position>();
    if (this->fileDrop.isvalid())
    {
        for (IndexT i = 0; i < this->fileDrop->created.Size(); i++)
        {
            const Game::Entity entity = this->fileDrop->created[i];
            if (scene->GetParent(entity) != Game::Entity::Invalid())
                continue;
            if (!scene->HasComponent(entity, position))
                continue;

            roots.Append(entity);
        }
    }
    else if (this->assetDrop != Game::Entity::Invalid() && scene->HasInstance(this->assetDrop) && scene->HasComponent(this->assetDrop, position))
    {
        roots.Append(this->assetDrop);
    }

    return roots;
}

//------------------------------------------------------------------------------
/**
*/
bool
ViewportPanel::IsDropping() const
{
    return this->dropScene.isvalid();
}

//------------------------------------------------------------------------------
/**
*/
void
ViewportPanel::BeginFileDrop(const char* path, const Math::vec3& onPlane)
{
    Ptr<Editor::Scene> scene = this->core->GetScene();
    if (!scene.isvalid())
        return;

    Ptr<Editor::EditCommandManager> manager = scene->GetCommandManager();
    if (!manager.isvalid())
        return;

    // The panel holds the same command the macro gets, which is what lets the frames after this one
    // know what the run made. A file that cannot be read leaves nothing behind, and the drop is
    // then a macro that the release closes without an entry under it
    this->dropScene = scene;
    this->fileDrop = Editor::InstantiatePrefabCommand::Create();
    this->fileDrop->scene = scene;
    this->fileDrop->path = path;

    // The macro stays open for the whole drag. It is what makes the instantiate and the placement
    // one undo entry, and what lets a drag that ends off the canvas take the instantiate back with
    // one undo
    manager->BeginMacro("Instantiate");
    manager->Execute(this->fileDrop);

    this->PreviewDrop(onPlane);
}

//------------------------------------------------------------------------------
/**
    The entity is made when the drag comes over the canvas, so the model is there to see while it is
    moved, and the release only writes where it ends up. What it is made with is up to the features
    that take the asset's type, the editor knows no asset.
*/
void
ViewportPanel::BeginAssetDrop(const IO::Path& asset, const Math::vec3& onPlane)
{
    Ptr<Editor::Scene> scene = this->core->GetScene();
    if (!scene.isvalid())
        return;

    Ptr<Editor::EditCommandManager> manager = scene->GetCommandManager();
    if (!manager.isvalid())
        return;

    Editor::EditorDroppedAsset made;
    if (!Editor::EditorFeatureRegistry::BuildAssetDrop(asset, made))
        return;

    manager->BeginMacro("Place asset");
    this->dropScene = scene;

    Ptr<Editor::CreateEntityCommand> create = Editor::CreateEntityCommand::Create();
    create->scene = scene;
    create->record.name = scene->UniqueEntityName(asset.GetFile());
    create->record.collection = scene->GetActiveCollection();
    manager->Execute(create);
    if (!scene->HasInstance(create->record.entity))
    {
        // nothing was made, and the abort that follows takes nothing back
        this->core->Log(Editor::LogMessageType::N_WARNING, Util::String("No entity could be made for ") + asset.AsString());
        return;
    }
    this->assetDrop = create->record.entity;

    for (IndexT i = 0; i < made.components.Size(); i++)
    {
        Ptr<Editor::AddComponentCommand> add = Editor::AddComponentCommand::Create();
        add->scene = scene;
        add->entity = this->assetDrop;
        add->component = made.components[i];
        add->value = made.values[i];
        manager->Execute(add);
    }

    this->PreviewDrop(onPlane);
}

//------------------------------------------------------------------------------
/**
    The authored positions are the ones the file brought with it, because a preview writes the sim
    world's instance and leaves the authoring world alone, so reading them back gives the same
    values as the first frame. The drag moves everything by the cursor's distance from the first
    root, which is what keeps the file's own layout.
*/
void
ViewportPanel::PreviewDrop(const Math::vec3& onPlane)
{
    this->dropPoint = onPlane;

    if (!this->dropScene.isvalid())
        return;

    Ptr<Editor::Scene> scene = this->dropScene;
    const Util::Array<Game::Entity> roots = this->DropRoots();
    if (roots.IsEmpty())
        return;

    Game::World* world = scene->GetAuthoringWorld();
    const Game::ComponentId position = Game::GetComponentId<Game::Position>();
    const Math::vec3 origin = world->GetComponent<Game::Position>(roots[0]);
    const Math::vec3 delta = this->dropPoint - origin;

    for (IndexT i = 0; i < roots.Size(); i++)
    {
        const Math::vec3 start = world->GetComponent<Game::Position>(roots[i]);
        const Game::Position pos(start + delta);
        scene->PreviewComponent(roots[i], position, &pos);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
ViewportPanel::CommitDrop()
{
    if (!this->dropScene.isvalid())
        return;

    Ptr<Editor::Scene> scene = this->dropScene;
    Ptr<Editor::EditCommandManager> manager = scene->GetCommandManager();
    if (!manager.isvalid())
        return;

    const Util::Array<Game::Entity> roots = this->DropRoots();
    if (!roots.IsEmpty())
    {
        Game::World* world = scene->GetAuthoringWorld();
        const Game::ComponentId position = Game::GetComponentId<Game::Position>();
        const Math::vec3 origin = world->GetComponent<Game::Position>(roots[0]);
        const Math::vec3 delta = this->dropPoint - origin;

        for (IndexT i = 0; i < roots.Size(); i++)
        {
            const Math::vec3 start = world->GetComponent<Game::Position>(roots[i]);
            const Game::Position pos(start + delta);

            Ptr<Editor::SetComponentCommand> command = Editor::SetComponentCommand::Create();
            command->scene = scene;
            command->entity = roots[i];
            command->component = position;
            command->newValue = Util::Blob(&pos, sizeof(pos));
            manager->Execute(command);
        }
    }

    // the asset is what was just put down, so it is what the inspector shows next, the way a
    // created entity is selected. A prefab keeps the selection it had, as before
    if (this->assetDrop != Game::Entity::Invalid() && scene->HasInstance(this->assetDrop) && scene == this->core->GetScene())
    {
        Util::Array<Game::Entity> selection;
        selection.Append(this->assetDrop);
        this->core->GetSelection()->SetSelection(selection);
    }

    manager->EndMacro();
    this->dropScene = nullptr;
    this->fileDrop = nullptr;
    this->assetDrop = Game::Entity::Invalid();
}

//------------------------------------------------------------------------------
/**
    The command holds the scene it ran against, so a drop is finished off against that one rather
    than against whichever tab happens to be showing.
*/
void
ViewportPanel::AbortDrop()
{
    if (this->dropScene.isvalid())
    {
        Ptr<Editor::EditCommandManager> manager = this->dropScene->GetCommandManager();
        if (manager.isvalid())
        {
            manager->EndMacro();

            // A file that could not be read, or an asset no entity could be made for, ran no
            // command, so there is nothing under the macro to take back, and undoing here would
            // take whatever the author did before the drop
            const bool madeSomething = this->fileDrop.isvalid() ? !this->fileDrop->created.IsEmpty() : this->assetDrop != Game::Entity::Invalid();
            if (madeSomething)
                manager->Undo();
        }
    }

    this->dropScene = nullptr;
    this->fileDrop = nullptr;
    this->assetDrop = Game::Entity::Invalid();
}

} // namespace Editor
//------------------------------------------------------------------------------
