#pragma once
//------------------------------------------------------------------------------
/**
    @class Editor::KeymapModal

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "core/refcounted.h"
#include "input/actionmap.h"
#include "input/key.h"
#include "input/modifier.h"
#include "util/array.h"
#include "util/delegate.h"
#include "util/string.h"

namespace Editor
{

class Shell;

class KeymapModal final : public Core::RefCounted
{
    __DeclareClass(KeymapModal)
public:
    KeymapModal();
    virtual ~KeymapModal();

    /// Prepare the modal. The core calls this at Setup. The core registers the command and the keybind there.
    bool Setup(Shell* core);
    /// Release what the modal holds.
    void Discard();

    /// Open the modal.
    void Show();

    /// Show the popup. The core calls this once per frame, inside the ImGui frame.
    void Draw();

    /// Take a key for the binding the modal is listening for. Return true when it took it, so the key does not
    /// run a keybind. The core calls this from its key handler.
    bool HandleKey(Input::Key::Code key, bool isPress, Input::Modifier::Code mods);

    /// true when the modal is listening for a control
    bool IsCapturing() const;

private:
    /// Open the modal. The keybind and the toolbar button call this.
    void HandleShow(const Util::Array<Util::String>& args);

    /// Take the mouse button or game pad control the modal is listening for. A key cannot be taken here,
    /// because a key comes through the shell.
    bool TakeControl();

    /// Put the control the modal took on the binding it was listening for, and stop listening.
    void ApplyControl(Input::SourceType source, IndexT code, Input::Modifier::Code mods);

    /// Show the action's row, with the name, the kind, the deadzone and the buttons that add a binding and
    /// remove the action. Returns true when the row removed its action, so the caller does not draw the rows
    /// under it.
    bool DrawActionRow(Input::ActionId action);

    /// Show one binding's row, with the control, its modifiers, its scale, and the buttons that rebind and
    /// remove it. Returns true when the row removed its binding, so the caller stops drawing the rows after
    /// it, which have moved up.
    bool DrawBindingRow(Input::ActionId action, IndexT bindingIndex);

    Shell* core;

    /// true when the modal is open
    bool visible;
    /// true when the modal must open the popup on the next draw
    bool openRequested;
    /// true when the modal must close the popup on the next draw
    bool closeRequested;

    /// the action the next control binds, InvalidAction while nothing is listening
    Input::ActionId capturingAction;
    /// the binding the next control binds, InvalidIndex when the control is for a new binding
    IndexT capturingBinding;

    /// The kind the next action is added as. It has to be a member rather than a local, because a combo is
    /// drawn from the value it is given every frame, and a local resets what was picked
    int newActionKind;

    static const IndexT MaxNameLength = 64;
    /// the name the next action is added with
    char nameBuffer[MaxNameLength];
    /// one name field per action. A text field has to hand ImGui the same buffer every frame it is being
    /// typed in, so the buffer cannot be a local, and any row can be the one being typed in
    char nameBuffers[Input::MaxActions][MaxNameLength];
};

} // namespace Editor
//------------------------------------------------------------------------------