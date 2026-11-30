#pragma once
//------------------------------------------------------------------------------
/**
    @class Input::ActionMap

    An action is a name for something the game asks for, such as "Jump". A binding is one control that can
    answer for it: a key with its modifiers, a mouse button, a game pad button, a game pad axis, or the mouse
    movement and wheel. Code asks for the action by name and does not care which control answered.

    Two files:

    - The definitions file holds the actions and their default bindings. It is part of the project and is
      never written.
    - The user file holds what one player changed. Save() writes it.

    Load() reads the definitions and then the user file over them. A player file only needs the actions the
    player changed.

    Save() writes every action as it is now. It does not write a list of changes, so the player file can be
    read on its own.

    The default paths are proj:work/keymap.json and user:keymap.json. The user path is the player's own
    directory, because a shipped build cannot write to its install directory.

    The file, as Save() writes it and as Load() reads it:

    {
      "version": 1,
      "players": [
        { "player": 0, "devices": [ { "device": "keyboardmouse" }, { "device": "gamepad", "deviceIndex": 0 } ] },
        { "player": 1, "devices": [ { "device": "gamepad", "deviceIndex": 1 } ] }
      ],
      "actions": {
        "Jump": {
          "kind": "digital",
          "bindings": [
            { "source": "key", "code": "Space", "mods": "", "scale": 1.0 },
            { "source": "key", "code": "E", "mods": "ctrl", "scale": 1.0 },
            { "source": "gamepadButton", "code": "AButton", "scale": 1.0 }
          ]
        },
        "MoveForward": {
          "kind": "analog",
          "deadzone": 0.15,
          "sensitivity": 1.0,
          "bindings": [
            { "source": "key", "code": "W", "scale": 1.0 },
            { "source": "gamepadAxis", "code": "LeftThumbYAxis", "scale": -1.0 },
            { "source": "mouseWheel", "code": "wheel", "scale": 1.0 }
          ]
        }
      }
    }

    A binding can leave out kind, deadzone, sensitivity, mods, scale and a player's deviceIndex. code is
    required, because it names the control. Each source names it its own way: Key names a key, MouseButton
    names a mouse button, GamePadBase names a pad button or axis, and the mouse uses x, y or wheel.

    A player's devices are a list. deviceIndex is the game pad slot that device reads, and it is the player
    number when the file leaves it out. The keyboard and mouse always use 0, because the input server has one
    of each. A player with one device can also write it as a single device name.

    Defaults: kind is digital, deadzone is 0.15 for an analog action and 0 for a digital one, sensitivity and
    scale are 1.0, and deviceIndex is the player number. A digital action cannot use mouseMove or mouseWheel,
    because those only answer with a value.

    An action id is the index of the action in the map, and the reads take that id. The ids follow the order
    the actions were added in. A reload changes bindings but never the order, so an id you keep is still the
    same action. A name the map does not have answers with InvalidAction, and a read on an invalid id answers
    with nothing.

    The state is one entry per action per player. A player is a slot with one or more devices on it. A binding
    only answers for a player whose slot has that device, so a pad binding does not answer for a player who
    only has the keyboard. A player can hold both, which is the usual case for a single character. Every player
    reads the same actions.

    The state is built once per frame, after the window events have been pumped. The input server polls the
    devices and then calls Evaluate(). A read before that point sees the frame being built.

    An edge is the frame a control changed. The map uses the device's own edge flags when it has them. The
    keyboard keeps a key's pressed state for one frame after the release event, so the release edge lands in
    the frame of the event and the held state clears in the frame after. A source with no edge flags, such as
    an axis, answers with the change of its value.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "core/refcounted.h"
#include "core/singleton.h"
#include "core/ptr.h"
#include "input/key.h"
#include "input/modifier.h"
#include "input/mousebutton.h"
#include "input/gamepad.h"
#include "input/keyboard.h"
#include "input/mouse.h"
#include "math/vec2.h"
#include "util/array.h"
#include "util/dictionary.h"
#include "util/fixedarray.h"
#include "util/string.h"
#include "util/stringatom.h"

namespace Input
{

/// The index of an action in the map. A name the map does not have answers with InvalidAction.
using ActionId = IndexT;
constexpr ActionId InvalidAction = InvalidIndex;

/// The size of the state block. The managed mirror reads it with the same stride, so both sides must use the
/// same numbers.
constexpr IndexT MaxActions = 256;
constexpr IndexT MaxPlayers = 4;
constexpr IndexT MaxBindingsPerAction = 8;
constexpr IndexT MaxDevicesPerPlayer = 2;

enum DeviceType
{
    InvalidDevice = 0,
    KeyboardMouseDevice,
    GamePadDevice,
};

enum SourceType
{
    InvalidSource = 0,
    KeySource,
    MouseButtonSource,
    GamePadButtonSource,
    GamePadAxisSource,
    MouseMoveSource,
    MouseWheelSource,
};

enum ActionKind
{
    DigitalAction = 0,
    AnalogAction,
};

/// One control. code is the code for its source: a Key::Code, a MouseButton::Code, or a GamePadBase button
/// or axis. For a mouse move it is the component, 0 for x and 1 for y.
struct ActionBinding
{
    SourceType source = InvalidSource;
    IndexT code = InvalidIndex;
    Input::Modifier::Code mods = Input::Modifier::NoModifier;
    float scale = 1.0f;
};

/// An action as the map holds it. Its bindings are a fixed block of MaxBindingsPerAction slots, so a binding
/// can be replaced without moving anything.
struct ActionEntry
{
    Util::StringAtom name;
    ActionKind kind = DigitalAction;
    float deadzone = 0.0f;
    float sensitivity = 1.0f;
    IndexT numBindings = 0;
    /// true when the action was removed
    bool removed = false;
};

/// One action for one player, as this frame built it. down and released are edges: they are true for one
/// frame only. The managed mirror reads this struct, so both sides must agree on its layout.
struct ActionState
{
    bool held = false;
    bool down = false;
    bool released = false;
    float value = 0.0f;
};

/// What an edge is measured against. The reads do not use this. edge says the frame already reported an
/// edge, so the keyboard's lagged pressed state does not report the same release twice.
struct ActionPrev
{
    bool held = false;
    bool edge = false;
};

/// One device a player can answer from. deviceIndex is the game pad slot. For the keyboard and mouse it is 0,
/// because the input server has one of each.
struct PlayerDevice
{
    DeviceType device = InvalidDevice;
    IndexT deviceIndex = 0;
};

/// A player as the devices its bindings can answer from. The block is fixed so a slot does not allocate, and
/// the first device is the one the player is reported as.
struct PlayerSlot
{
    PlayerDevice devices[MaxDevicesPerPlayer];
    IndexT numDevices = 0;
};

//------------------------------------------------------------------------------
/**
*/
class ActionMap : public Core::RefCounted
{
    __DeclareClass(ActionMap);
    __DeclareInterfaceSingleton(ActionMap);
public:
    /// constructor
    ActionMap();
    /// destructor
    virtual ~ActionMap();

    /// Open the map. This allocates the state and the tables.
    void Open();
    /// close the map
    void Close();
    /// return true if open
    bool IsOpen() const;

    /// The two files. The definitions are the project's and are never written. The user file is the
    /// player's, and Save() writes it. Load() reads the definitions and then the user file over them.
    void SetDefaultPath(const Util::String& path);
    const Util::String& GetDefaultPath() const;
    void SetUserPath(const Util::String& path);
    const Util::String& GetUserPath() const;

    /// Add an action. The id it returns is the index the reads take, and it does not change on a reload. A
    /// slot a removed action left is not used again, so a new action always goes at the end.
    ActionId Register(const Util::String& name, ActionKind kind, float deadzone = 0.0f);
    /// Change an action's kind and deadzone. The reads use both from the next frame.
    void SetAction(ActionId action, ActionKind kind, float deadzone);
    /// Change an action's name. The id does not change, because the id is the index the reads take, so code
    /// that already has the id keeps working. Returns false when the name is empty or another action already
    /// has it.
    bool RenameAction(ActionId action, const Util::String& name);
    /// Drop an action. The slot it had is not used again this session, because an id is the index the reads
    /// take and the actions after it must not move, so the next action added takes a new slot at the end.
    /// Returns false when the action is not one in use.
    bool RemoveAction(ActionId action);
    /// true when the action was removed. Its id is still a slot in the map, but nothing answers for it
    bool IsRemoved(ActionId action) const;
    /// Add a binding. A rebinding screen calls this after ClearBindings.
    void AddBinding(ActionId action, SourceType source, IndexT code, Input::Modifier::Code mods, float scale = 1.0f);
    /// Put a control on a binding the action already has. Returns false when the index is not one in use.
    bool SetBinding(ActionId action, IndexT bindingIndex, SourceType source, IndexT code, Input::Modifier::Code mods, float scale);
    /// Drop one binding. The bindings after it move up, so their indexes change.
    bool RemoveBinding(ActionId action, IndexT bindingIndex);
    /// Drop every binding an action has, so the next ones added are the only ones
    void ClearBindings(ActionId action);

    /// the action a name refers to, or InvalidAction when the map does not have it
    ActionId FindAction(const Util::String& name) const;
    /// the number of slots the map has, including the ones a removed action left
    SizeT GetNumActions() const;

    /// the action and one of its bindings, by index
    const ActionEntry& GetAction(ActionId action) const;
    const ActionBinding& GetBinding(ActionId action, IndexT bindingIndex) const;
    /// how many bindings an action has
    IndexT GetBindingCount(ActionId action) const;

    /// Put one device on a player slot and drop the devices it had. That device is the one the player is
    /// reported as.
    void SetPlayerDevice(IndexT playerIndex, DeviceType device, IndexT deviceIndex);
    /// Add a device to a player slot without removing the devices it already has. Returns false when the slot
    /// is full.
    bool AddPlayerDevice(IndexT playerIndex, DeviceType device, IndexT deviceIndex);
    /// the first device on a slot, which is the device the player is reported as
    DeviceType GetPlayerDevice(IndexT playerIndex) const;
    /// true when a player can answer from this device
    bool PlayerHasDevice(IndexT playerIndex, DeviceType device) const;
    /// the slot a player reads a device from, or InvalidIndex when the player does not have that device
    IndexT GetPlayerDeviceIndex(IndexT playerIndex, DeviceType device) const;

    /// Read the definitions and then the user file over them. Returns false when neither file had anything.
    bool Load();
    /// Read one file over the map as it is now, without reading the other path. The editor's keymap modal
    /// reloads the definitions with this.
    bool LoadFrom(const Util::String& path);
    /// Write every action as it is now, to the user file.
    bool Save();
    /// Write every action as it is now, to a file. The editor's keymap modal writes the definitions with this,
    /// because the definitions are the file it edits.
    bool SaveTo(const Util::String& path);

    /// build this frame's state. Called by the input server after the events have been pumped
    void Evaluate();

    /// the state for one action and one player
    const ActionState& GetState(ActionId action, IndexT playerIndex) const;

    bool IsHeld(ActionId action, IndexT playerIndex) const;
    bool IsPressed(ActionId action, IndexT playerIndex) const;
    bool IsReleased(ActionId action, IndexT playerIndex) const;

    /// the analog value of one action. A stick or a trigger answers with this.
    float GetValue(ActionId action, IndexT playerIndex) const;

    /// two actions as one axis: the positive action's value minus the negative one's
    float GetAxis(ActionId negativeAction, ActionId positiveAction, IndexT playerIndex) const;
    /// two axes as a pair
    Math::vec2 GetAxis2(ActionId negativeX, ActionId positiveX, ActionId negativeY, ActionId positiveY, IndexT playerIndex) const;

    /// the player that last triggered an action, or InvalidIndex when none has
    IndexT GetLastActionPlayer(ActionId action) const;

    /// The names the file writes a control with. The editor's keymap modal draws a binding with these.
    static Util::String SourceToString(SourceType source);
    static Util::String KindToString(ActionKind kind);
    static Util::String CodeToString(SourceType source, IndexT code);

private:
    /// what one binding answers for one player this frame, and the edge the device reported for it
    float ReadBinding(const ActionEntry& action, const ActionBinding& binding, IndexT playerIndex,
        const Ptr<Input::Keyboard>& keyboard, const Ptr<Input::Mouse>& mouse, const Ptr<Input::GamePad>& gamePad,
        bool& outDown, bool& outUp) const;

    static SourceType SourceFromString(const Util::String& str);
    static DeviceType DeviceFromString(const Util::String& str);
    static Util::String DeviceToString(DeviceType device);
    static ActionKind KindFromString(const Util::String& str);
    static IndexT CodeFromString(SourceType source, const Util::String& str);

    /// Read one file and put it over the map as it is now. Returns the number of actions it applied.
    IndexT ReadFile(const Util::String& path);

    /// Build the name to id lookup from the actions that are still there. A key in a dictionary cannot be
    /// changed or removed, so a rename or a removal builds the whole index again.
    void RebuildIndex();

    bool isOpen;
    Util::String defaultPath;
    Util::String userPath;
    Util::Array<ActionEntry> actions;
    Util::FixedArray<ActionBinding> bindings;
    Util::FixedArray<ActionState> states;
    Util::FixedArray<ActionPrev> prev;
    Util::FixedArray<IndexT> lastPlayer;
    Util::FixedArray<PlayerSlot> players;
    Util::Dictionary<Util::StringAtom, ActionId> actionIndex;
};

//------------------------------------------------------------------------------
/**
    The reads as code uses them. They are the map's calls without naming the object.
*/
inline ActionId
FindAction(const Util::String& name)
{
    if (!ActionMap::HasInstance())
        return InvalidIndex;
    return ActionMap::Instance()->FindAction(name);
}

//------------------------------------------------------------------------------
/**
*/
inline bool
IsActionHeld(ActionId action, IndexT playerIndex = 0)
{
    if (!ActionMap::HasInstance())
        return false;
    return ActionMap::Instance()->IsHeld(action, playerIndex);
}

//------------------------------------------------------------------------------
/**
*/
inline bool
IsActionPressed(ActionId action, IndexT playerIndex = 0)
{
    if (!ActionMap::HasInstance())
        return false;
    return ActionMap::Instance()->IsPressed(action, playerIndex);
}

//------------------------------------------------------------------------------
/**
*/
inline bool
IsActionReleased(ActionId action, IndexT playerIndex = 0)
{
    if (!ActionMap::HasInstance())
        return false;
    return ActionMap::Instance()->IsReleased(action, playerIndex);
}

//------------------------------------------------------------------------------
/**
*/
inline float
GetActionValue(ActionId action, IndexT playerIndex = 0)
{
    if (!ActionMap::HasInstance())
        return 0.0f;
    return ActionMap::Instance()->GetValue(action, playerIndex);
}

//------------------------------------------------------------------------------
/**
*/
inline float
GetAxis(ActionId negativeAction, ActionId positiveAction, IndexT playerIndex = 0)
{
    if (!ActionMap::HasInstance())
        return 0.0f;
    return ActionMap::Instance()->GetAxis(negativeAction, positiveAction, playerIndex);
}

//------------------------------------------------------------------------------
/**
*/
inline Math::vec2
GetAxis2(ActionId negativeX, ActionId positiveX, ActionId negativeY, ActionId positiveY, IndexT playerIndex = 0)
{
    if (!ActionMap::HasInstance())
        return Math::vec2(0.0f, 0.0f);
    return ActionMap::Instance()->GetAxis2(negativeX, positiveX, negativeY, positiveY, playerIndex);
}

//------------------------------------------------------------------------------
/**
*/
inline IndexT
GetLastActionPlayer(ActionId action)
{
    if (!ActionMap::HasInstance())
        return InvalidIndex;
    return ActionMap::Instance()->GetLastActionPlayer(action);
}

} // namespace Input
//------------------------------------------------------------------------------
