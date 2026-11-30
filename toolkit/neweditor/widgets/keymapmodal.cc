//------------------------------------------------------------------------------
//  @file keymapmodal.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "neweditor/widgets/keymapmodal.h"
#include "neweditor/api/shell.h"
#include "neweditor/console/editorcommands.h"
#include "neweditor/input/editorkeybinds.h"
#include "neweditor/base/drawsurface.h"
#include "neweditor/base/iconregistry.h"
#include "neweditor/base/palette.h"
#include "input/inputserver.h"
#include "input/mouse.h"
#include "input/mousebutton.h"
#include "input/gamepad.h"
#include "imgui.h"

namespace Editor
{

__ImplementClass(Editor::KeymapModal, 'KPMO', Core::RefCounted);

// The popup is named by this, so the open and the begin have to say the same thing
static const char* KeymapPopup = "keymap";

// The size the popup takes on appearing, as a part of the window it is drawn in. The table is the part that
// scrolls, so the height is what makes the whole map worth listing
static const float ModalWidthFraction = 0.6f;
static const float ModalHeightFraction = 0.8f;

// The width the table needs to hold every column at the width it asks for. A table that does not fit shrinks
// its columns, and a column that is shrunk clips the widget inside it, so the popup does not go below this on
// a small window
static const float MinModalWidth = 650.0f;

// The widths the action, the kind, the deadzone and the scale cost, which is what makes the control column
// line up between rows. The button column takes the width of the glyphs it draws. The kind column is the
// longest word it holds plus the arrow the combo draws beside it, and the number columns are a value plus
// the frame around it
static const float ActionColumnWidth = 165.0f;
static const float KindColumnWidth = 120.0f;
static const float DeadzoneColumnWidth = 120.0f;
static const float ScaleColumnWidth = 125.0f;

// A stick or a trigger has to be moved this far before it counts as the control the modal is listening for.
// Both are 0 at rest, so this is half way on either, and a control that is not touched would otherwise be
// taken as the binding
static const float AxisCaptureThreshold = 0.5f;

//------------------------------------------------------------------------------
/**
*/
KeymapModal::KeymapModal() :
    core(nullptr),
    visible(false),
    openRequested(false),
    closeRequested(false),
    capturingAction(Input::InvalidAction),
    capturingBinding(InvalidIndex),
    newActionKind((int)Input::DigitalAction)
{
    this->nameBuffer[0] = 0;

    for (IndexT i = 0; i < Input::MaxActions; i++)
        this->nameBuffers[i][0] = 0;
}

//------------------------------------------------------------------------------
/**
*/
KeymapModal::~KeymapModal()
{
    // empty
}

//------------------------------------------------------------------------------
/**
    The modal is built with the core, which is what draws it every frame. It is never visible until asked.

    The command and the keybind are registered here, which is what makes Ctrl+M the same route as typing
    'keymap' in the console or pressing the button on the toolbar.
*/
bool
KeymapModal::Setup(Shell* core)
{
    this->core = core;

    core->GetCommands().Register("keymap", "open the keymap",
        Util::Delegate<void(const Util::Array<Util::String>&)>::FromMethod<KeymapModal, &KeymapModal::HandleShow>(this));
    core->GetKeybinds().Register("keymap.open", Input::Key::M, Input::Modifier::ControlModifier, "keymap");

    return true;
}

//------------------------------------------------------------------------------
/**
*/
void
KeymapModal::Discard()
{
    this->core = nullptr;
    this->visible = false;
    this->openRequested = false;
    this->closeRequested = false;
    this->capturingAction = Input::InvalidAction;
    this->capturingBinding = InvalidIndex;
}

//------------------------------------------------------------------------------
/**
*/
void
KeymapModal::Show()
{
    this->visible = true;
    this->openRequested = true;
    this->closeRequested = false;
}

//------------------------------------------------------------------------------
/**
*/
void
KeymapModal::HandleShow(const Util::Array<Util::String>& args)
{
    (void)args;
    this->Show();
}

//------------------------------------------------------------------------------
/**
*/
bool
KeymapModal::IsCapturing() const
{
    return this->capturingAction != Input::InvalidAction;
}

//------------------------------------------------------------------------------
/**
    Take a key for the binding the modal is listening for, and return true when it took it. The core calls
    this from its key handler, before the keybinds, so a key pressed while the modal is listening does not
    run the keybind it would otherwise have run.

    Escape is left alone, because that is the key that stops the listening.
*/
bool
KeymapModal::HandleKey(Input::Key::Code key, bool isPress, Input::Modifier::Code mods)
{
    if (!this->IsCapturing())
        return false;

    if (!isPress || key == Input::Key::InvalidKey || key == Input::Key::Escape)
        return false;

    this->ApplyControl(Input::KeySource, (IndexT)key, mods);
    return true;
}

//------------------------------------------------------------------------------
/**
    Take the mouse button or game pad control the modal is listening for, and return true when it took one.

    A key cannot be taken here, because a key comes through the shell. The mouse and the game pad do not, so
    this reads them from the devices.

    The core calls this at the start of the draw, before anything is drawn, so the click that started the
    listening is not taken as the control itself.
*/
bool
KeymapModal::TakeControl()
{
    if (!this->IsCapturing())
        return false;

    if (!Input::InputServer::HasInstance())
        return false;

    Input::InputServer* server = Input::InputServer::Instance();

    const Ptr<Input::Mouse>& mouse = server->GetDefaultMouse();
    if (mouse.isvalid())
    {
        for (IndexT i = 0; i < (IndexT)Input::MouseButton::NumMouseButtons; i++)
        {
            if (!mouse->ButtonPressed((Input::MouseButton::Code)i))
                continue;

            this->ApplyControl(Input::MouseButtonSource, i, Input::Modifier::NoModifier);
            return true;
        }
    }

    const Ptr<Input::GamePad> gamePad = server->GetDefaultGamePad(0);
    if (gamePad.isvalid() && gamePad->IsConnected())
    {
        for (IndexT i = 0; i < (IndexT)Input::GamePad::NumButtons; i++)
        {
            if (!gamePad->ButtonPressed((Input::GamePad::Button)i))
                continue;

            this->ApplyControl(Input::GamePadButtonSource, i, Input::Modifier::NoModifier);
            return true;
        }

        for (IndexT i = 0; i < (IndexT)Input::GamePad::NumAxes; i++)
        {
            const float value = gamePad->GetAxisValue((Input::GamePad::Axis)i);
            if (value < AxisCaptureThreshold && value > -AxisCaptureThreshold)
                continue;

            this->ApplyControl(Input::GamePadAxisSource, i, Input::Modifier::NoModifier);
            return true;
        }
    }

    return false;
}

//------------------------------------------------------------------------------
/**
    Put the control the modal took on the binding it was listening for, and stop listening. A new binding is
    added at the end, and a binding that was already there keeps the scale it had.
*/
void
KeymapModal::ApplyControl(Input::SourceType source, IndexT code, Input::Modifier::Code mods)
{
    Input::ActionMap* map = Input::ActionMap::Instance();

    if (this->capturingBinding == InvalidIndex)
    {
        map->AddBinding(this->capturingAction, source, code, mods, 1.0f);
    }
    else
    {
        const Input::ActionBinding& binding = map->GetBinding(this->capturingAction, this->capturingBinding);
        map->SetBinding(this->capturingAction, this->capturingBinding, source, code, mods, binding.scale);
    }

    this->capturingAction = Input::InvalidAction;
    this->capturingBinding = InvalidIndex;
}

//------------------------------------------------------------------------------
/**
    The action's row. The name, the kind and the deadzone are part of the definition, so they are edited here
    rather than shown. The plus starts the listening for a new binding, and the trash removes the action.
    Returns true when the row removed it, so the caller does not draw the rows under it.
*/
bool
KeymapModal::DrawActionRow(Input::ActionId action)
{
    Input::ActionMap* map = Input::ActionMap::Instance();
    const Input::ActionEntry& entry = map->GetAction(action);

    ImGui::TableNextRow();

    // Every row draws the same glyphs, so the glyph alone is the same id on every row and a button would
    // share its hover and active state with the rest of the table. The row is id by the action's index rather
    // than by its name, because the index does not change when the name is renamed, and a field that is being
    // typed in is remembered by ImGui through its id
    ImGui::PushID((int)action);

    ImGui::TableSetColumnIndex(0);

    // The field needs a buffer it keeps from frame to frame, so the name is copied out of the atom. The copy
    // does not disturb a field that is being typed in, because ImGui keeps its own text for the active field
    // and writes into the buffer when the field is committed
    char* buffer = this->nameBuffers[action];
    const char* name = entry.name.Value();
    IndexT i = 0;
    while (i < MaxNameLength - 1 && name[i] != 0)
    {
        buffer[i] = name[i];
        i++;
    }
    buffer[i] = 0;

    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    if (ImGui::InputText("##name", buffer, MaxNameLength, ImGuiInputTextFlags_CharsNoBlank))
        map->RenameAction(action, Util::String(buffer));

    ImGui::TableSetColumnIndex(1);

    // A table column gives an item 65% of its width, so a widget in a column has to be told to take the
    // whole column. Inside a column, the available region is the column without the padding ImGui draws
    // around an item
    int kind = entry.kind == Input::AnalogAction ? 1 : 0;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    if (ImGui::Combo("##kind", &kind, "digital\0analog\0"))
        map->SetAction(action, kind == 0 ? Input::DigitalAction : Input::AnalogAction, entry.deadzone);

    ImGui::TableSetColumnIndex(2);

    float deadzone = entry.deadzone;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    if (ImGui::InputFloat("##deadzone", &deadzone, 0.01f))
        map->SetAction(action, entry.kind, deadzone);

    ImGui::TableSetColumnIndex(3);
    ImGui::PushStyleColor(ImGuiCol_Text, ColorFromHex(PaletteMuted));
    ImGui::TextUnformatted(Util::String::Sprintf("%d bindings", (int)entry.numBindings).AsCharPtr());
    ImGui::PopStyleColor();

    ImGui::TableSetColumnIndex(5);
    if (IconButton(IconGlyph("plus"), "Add a binding, then press a key, a button or move a stick"))
    {
        this->capturingAction = action;
        this->capturingBinding = InvalidIndex;
    }

    ImGui::SameLine();
    const bool removed = IconButton(IconGlyph("trash-2"), "Remove this action");
    if (removed)
    {
        map->RemoveAction(action);
        this->core->Log(LogMessageType::N_SYSTEM, "Removed action " + entry.name.AsString());

        // The row that was being listened to is gone, so the listening stops with it
        if (this->capturingAction == action)
        {
            this->capturingAction = Input::InvalidAction;
            this->capturingBinding = InvalidIndex;
        }
    }

    ImGui::PopID();

    return removed;
}

//------------------------------------------------------------------------------
/**
    One binding's row. The control is the accent color while the row is the one listening, because that is
    the state the row cannot show by its text alone.
*/
bool
KeymapModal::DrawBindingRow(Input::ActionId action, IndexT bindingIndex)
{
    Input::ActionMap* map = Input::ActionMap::Instance();
    const Input::ActionEntry& entry = map->GetAction(action);
    const Input::ActionBinding& binding = map->GetBinding(action, bindingIndex);

    ImGui::TableNextRow();

    // The same id as the action's row. The index is used rather than the name, because the name can be
    // renamed, and an id that changes while a field is being typed in loses the field's state
    ImGui::PushID((int)action);
    ImGui::PushID((int)bindingIndex);

    ImGui::TableSetColumnIndex(3);

    const bool listening = this->capturingAction == action && this->capturingBinding == bindingIndex;
    if (listening)
        ImGui::PushStyleColor(ImGuiCol_Text, ColorFromHex(PaletteAccent));

    const Util::String control = Input::ActionMap::CodeToString(binding.source, binding.code);
    ImGui::TextUnformatted(control.AsCharPtr());

    if (listening)
        ImGui::PopStyleColor();

    // The modifiers are part of the binding, so they are shown with the control rather than in a column of
    // their own
    const Util::String mods = Input::Modifier::ToString(binding.mods);
    if (!mods.IsEmpty())
    {
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, ColorFromHex(PaletteMuted));
        ImGui::TextUnformatted(mods.AsCharPtr());
        ImGui::PopStyleColor();
    }

    ImGui::TableSetColumnIndex(4);

    float scale = binding.scale;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    if (ImGui::InputFloat("##scale", &scale, 0.05f))
        map->SetBinding(action, bindingIndex, binding.source, binding.code, binding.mods, scale);

    ImGui::TableSetColumnIndex(5);
    if (IconButton(IconGlyph("pencil-line"), "Take the next control for this binding"))
    {
        this->capturingAction = action;
        this->capturingBinding = bindingIndex;
    }

    ImGui::SameLine();
    const bool removed = IconButton(IconGlyph("trash-2"), "Remove this binding");
    if (removed)
        map->RemoveBinding(action, bindingIndex);

    ImGui::PopID();
    ImGui::PopID();

    return removed;
}

//------------------------------------------------------------------------------
/**
    The popup centers on the viewport and takes its size on appearing, which is a part of the window rather
    than a fixed number, so a modal the user resized keeps that shape until the layout is reset. The file line
    and the new action are at the top, the hint at the bottom, and the rows are the scroll region in between.
*/
void
KeymapModal::Draw()
{
    if (!this->visible)
        return;

    if (this->core == nullptr)
        return;

    if (!Input::ActionMap::HasInstance())
        return;

    Input::ActionMap* map = Input::ActionMap::Instance();

    this->TakeControl();

    if (this->openRequested)
    {
        ImGui::OpenPopup(KeymapPopup);
        this->openRequested = false;
    }

    const ImGuiViewport* viewport = ImGui::GetMainViewport();

    // The work area is the part of the window the editor draws in, which is what the modal centers on and what
    // the size is measured against
    float width = viewport->WorkSize.x * ModalWidthFraction;
    if (width < MinModalWidth)
        width = MinModalWidth;

    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
        viewport->WorkPos.y + viewport->WorkSize.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(width, viewport->WorkSize.y * ModalHeightFraction), ImGuiCond_Appearing);

    bool open = true;
    if (ImGui::BeginPopupModal(KeymapPopup, &open))
    {
        // Escape closes. ImGui only closes a popup on Escape when keyboard navigation is enabled, which this
        // editor does not enable, so the modal closes it itself. The route is global, so that the key reaches
        // the popup whether or not its window is the focused one
        if (ImGui::Shortcut(ImGuiKey_Escape, ImGuiInputFlags_RouteGlobal))
        {
            this->capturingAction = Input::InvalidAction;
            this->capturingBinding = InvalidIndex;
            this->closeRequested = true;
        }

        ImGui::TextDisabled("Definitions, read from %s", map->GetDefaultPath().AsCharPtr());
        ImGui::SameLine();

        // The rows draw the same glyphs as these, so each is id by what it does rather than by the glyph
        ImGui::PushID("save");
        if (IconButton(IconGlyph("save"), "Write the keymap definition file"))
            map->SaveTo(map->GetDefaultPath());
        ImGui::PopID();

        ImGui::SameLine();
        ImGui::PushID("reload");
        if (IconButton(IconGlyph("refresh-cw"), "Read the keymap definition file over the map"))
            map->LoadFrom(map->GetDefaultPath());
        ImGui::PopID();

        ImGui::Separator();

        // The new action. The name is what the file writes, so what is typed here is what the file holds
        ImGui::PushID("new_action");

        // The combo is the longest word it holds plus the arrow it draws inside its frame, and the button is
        // the glyph plus its frame. The name takes what is left of the line, so the three stay on one row
        const ImGuiStyle& style = ImGui::GetStyle();
        const char* addGlyph = IconGlyph("plus");
        const float comboWidth = ImGui::CalcTextSize("digital").x + ImGui::GetFrameHeight() +
            style.FramePadding.x * 2.0f + style.ItemInnerSpacing.x;
        const float addWidth = (addGlyph != nullptr ? ImGui::CalcTextSize(addGlyph).x : ImGui::CalcTextSize("Add").x) +
            style.FramePadding.x * 2.0f;

        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - comboWidth - addWidth - 2 * style.ItemSpacing.x);
        ImGui::InputText("##name", this->nameBuffer, MaxNameLength, ImGuiInputTextFlags_CharsNoBlank);
        ImGui::SameLine();

        ImGui::SetNextItemWidth(comboWidth);
        ImGui::Combo("##kind", &this->newActionKind, "digital\0analog\0");
        ImGui::SameLine();
        if (IconButton(addGlyph, "Add an action with this name"))
        {
            const Util::String name(this->nameBuffer);
            if (!name.IsEmpty())
            {
                const Input::ActionId added = map->Register(name,
                    this->newActionKind == 0 ? Input::DigitalAction : Input::AnalogAction,
                    this->newActionKind == 0 ? 0.0f : 0.15f);

                if (added != Input::InvalidAction)
                    this->core->Log(LogMessageType::N_SYSTEM, "Added action " + name);
            }
        }
        ImGui::PopID();

        ImGui::Separator();

        const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH |
            ImGuiTableFlags_NoSavedSettings | ImGuiTableFlags_SizingFixedFit;

        if (ImGui::BeginTable("keymap", 6, flags))
        {
            ImGui::TableSetupColumn("action", ImGuiTableColumnFlags_WidthFixed, ActionColumnWidth);
            ImGui::TableSetupColumn("kind", ImGuiTableColumnFlags_WidthFixed, KindColumnWidth);
            ImGui::TableSetupColumn("deadzone", ImGuiTableColumnFlags_WidthFixed, DeadzoneColumnWidth);
            ImGui::TableSetupColumn("control", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("scale", ImGuiTableColumnFlags_WidthFixed, ScaleColumnWidth);
            ImGui::TableSetupColumn("binding", ImGuiTableColumnFlags_WidthFixed);

            ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted("Action");
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted("Kind");
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted("Deadzone");
            ImGui::TableSetColumnIndex(3);
            ImGui::TextUnformatted("Control");
            ImGui::TableSetColumnIndex(4);
            ImGui::TextUnformatted("Scale");
            ImGui::TableSetColumnIndex(5);
            ImGui::TextUnformatted("Binding");

            const IndexT numActions = (IndexT)map->GetNumActions();
            IndexT shown = 0;
            for (IndexT a = 0; a < numActions; a++)
            {
                // A removed action keeps its slot so the ids after it stay, so its row is not drawn
                if (map->IsRemoved(a))
                    continue;

                shown++;

                if (this->DrawActionRow(a))
                    continue;

                if (map->GetBindingCount(a) == 0)
                {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(3);
                    ImGui::TextDisabled("(no bindings)");
                    continue;
                }

                for (IndexT b = 0; b < map->GetBindingCount(a); b++)
                {
                    // A binding that was removed moves the ones after it up, so the rows for this action stop
                    // here and draw again next frame
                    if (this->DrawBindingRow(a, b))
                        break;
                }
            }

            if (shown == 0)
                ImGui::TextDisabled("Nothing defined");

            ImGui::EndTable();
        }

        // The hint says what a row that is listening means, because a listening row looks like a selected
        // row. It also says what a control can be, because a game pad stick is not a key and the modal takes
        // it the same way
        ImGui::PushStyleColor(ImGuiCol_Text, ColorFromHex(this->IsCapturing() ? PaletteAccent : PaletteMuted));
        if (this->IsCapturing())
        {
            const Util::String hint = Util::String("Listening for a control on ") +
                map->GetAction(this->capturingAction).name.AsString() +
                ". Press a key, a mouse button or a game pad button, or move a stick. Escape to stop";

            ImGui::TextUnformatted(hint.AsCharPtr());
        }
        else
            ImGui::TextUnformatted("Type in an action name and press Enter to rename it. Click the pencil on a binding and press a control to bind it. The trash removes a row. Escape closes");

        ImGui::PopStyleColor();

        if (this->closeRequested)
        {
            ImGui::CloseCurrentPopup();
            this->closeRequested = false;
            this->visible = false;
            this->capturingAction = Input::InvalidAction;
            this->capturingBinding = InvalidIndex;
        }

        ImGui::EndPopup();
    }

    // ImGui itself closing the popup, Escape through the nav, lands here too
    if (!open)
    {
        this->visible = false;
        this->capturingAction = Input::InvalidAction;
        this->capturingBinding = InvalidIndex;
    }
}

} // namespace Editor
//------------------------------------------------------------------------------