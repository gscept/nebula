//------------------------------------------------------------------------------
//  @file actionmap.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "input/actionmap.h"
#include "input/inputserver.h"
#include "io/ioserver.h"
#include "io/jsonreader.h"
#include "io/jsonwriter.h"
#include "io/stream.h"
#include "io/uri.h"

namespace Input
{
__ImplementClass(Input::ActionMap, 'INAM', Core::RefCounted);
__ImplementInterfaceSingleton(Input::ActionMap);

using namespace Util;

//------------------------------------------------------------------------------
/**
*/
ActionMap::ActionMap() :
    isOpen(false),
    defaultPath("proj:work/keymap.json"),
    userPath("user:keymap.json"),
    bindings(MaxActions * MaxBindingsPerAction),
    states(MaxActions * MaxPlayers),
    prev(MaxActions * MaxPlayers),
    lastPlayer(MaxActions),
    players(MaxPlayers)
{
    __ConstructInterfaceSingleton;
}

//------------------------------------------------------------------------------
/**
*/
ActionMap::~ActionMap()
{
    if (this->IsOpen())
    {
        this->Close();
    }
    __DestructInterfaceSingleton;
}

//------------------------------------------------------------------------------
/**
*/
void
ActionMap::Open()
{
    n_assert(!this->isOpen);
    this->isOpen = true;

    // Player 0 is the keyboard, the mouse and the first pad, because one character usually has all three. The
    // players after it are pads. The file can change this.
    for (IndexT p = 0; p < MaxPlayers; p++)
    {
        this->SetPlayerDevice(p, (p == 0) ? KeyboardMouseDevice : GamePadDevice, p);
        if (p == 0)
            this->AddPlayerDevice(p, GamePadDevice, 0);
    }

    this->bindings.Fill(ActionBinding());
    this->states.Fill(ActionState());
    this->prev.Fill(ActionPrev());
    this->lastPlayer.Fill(InvalidIndex);
}

//------------------------------------------------------------------------------
/**
*/
void
ActionMap::Close()
{
    n_assert(this->isOpen);

    this->actions.Clear();
    this->actionIndex.Clear();
    this->bindings.Fill(ActionBinding());
    this->states.Fill(ActionState());
    this->prev.Fill(ActionPrev());
    this->lastPlayer.Fill(InvalidIndex);

    this->isOpen = false;
}

//------------------------------------------------------------------------------
/**
*/
bool
ActionMap::IsOpen() const
{
    return this->isOpen;
}

//------------------------------------------------------------------------------
/**
*/
void
ActionMap::SetDefaultPath(const Util::String& path)
{
    this->defaultPath = path;
}

//------------------------------------------------------------------------------
/**
*/
const Util::String&
ActionMap::GetDefaultPath() const
{
    return this->defaultPath;
}

//------------------------------------------------------------------------------
/**
*/
void
ActionMap::SetUserPath(const Util::String& path)
{
    this->userPath = path;
}

//------------------------------------------------------------------------------
/**
*/
const Util::String&
ActionMap::GetUserPath() const
{
    return this->userPath;
}

//------------------------------------------------------------------------------
/**
    An action gets its id from the order it was registered in, and the id is what the reads take. An action
    that already has a name is not registered twice: the call answers with the id it already has, so an id you
    keep is still the same action after a reload.
*/
ActionId
ActionMap::Register(const Util::String& name, ActionKind kind, float deadzone)
{
    n_assert(this->isOpen);

    const ActionId existing = this->FindAction(name);
    if (existing != InvalidIndex)
        return existing;

    if (this->actions.Size() >= MaxActions)
    {
        n_warning("Keymap is full and did not take the action %s\n", name.AsCharPtr());
        return InvalidIndex;
    }

    const ActionId id = (ActionId)this->actions.Size();

    ActionEntry entry;
    entry.name = name;
    entry.kind = kind;
    entry.deadzone = deadzone;
    this->actions.Append(entry);
    this->actionIndex.Add(Util::StringAtom(name), id);

    return id;
}

//------------------------------------------------------------------------------
/**
*/
void
ActionMap::SetAction(ActionId action, ActionKind kind, float deadzone)
{
    n_assert(this->isOpen);

    if (action == InvalidAction || action >= (IndexT)this->actions.Size())
        return;

    ActionEntry& entry = this->actions[action];
    entry.kind = kind;
    entry.deadzone = deadzone;
}

//------------------------------------------------------------------------------
/**
*/
bool
ActionMap::RenameAction(ActionId action, const Util::String& name)
{
    n_assert(this->isOpen);

    if (action == InvalidAction || action >= (IndexT)this->actions.Size())
        return false;

    if (name.IsEmpty())
        return false;

    const ActionId other = this->FindAction(name);
    if (other != InvalidIndex && other != action)
    {
        n_warning("Another action is already named %s\n", name.AsCharPtr());
        return false;
    }

    ActionEntry& entry = this->actions[action];
    entry.name = name;

    this->RebuildIndex();

    return true;
}

//------------------------------------------------------------------------------
/**
    Build the name to id lookup from the actions that are still there. A key in a dictionary cannot be changed
    or removed, so a rename or a removal builds the whole index again.
*/
void
ActionMap::RebuildIndex()
{
    this->actionIndex.Clear();

    for (IndexT i = 0; i < (IndexT)this->actions.Size(); i++)
    {
        if (this->actions[i].removed)
            continue;

        this->actionIndex.Add(Util::StringAtom(this->actions[i].name), i);
    }
}

//------------------------------------------------------------------------------
/**
    Drop an action, and return true. The slot it had is not used again this session, because an id is the
    index the reads take and moving the entries after it would move their ids. The next action added takes a
    new slot at the end. Returns false when the action is not one in use.
*/
bool
ActionMap::RemoveAction(ActionId action)
{
    n_assert(this->isOpen);

    if (action == InvalidAction || action >= (IndexT)this->actions.Size())
        return false;

    ActionEntry& entry = this->actions[action];
    if (entry.removed)
        return false;

    entry.removed = true;
    entry.numBindings = 0;

    // Evaluate does not build a state for a removed action any more, so the block the managed mirror reads
    // has to be cleared here. Otherwise it keeps the value the action had on its last frame
    for (IndexT p = 0; p < MaxPlayers; p++)
        this->states[p * MaxActions + action] = ActionState();

    this->lastPlayer[action] = InvalidIndex;

    this->RebuildIndex();

    return true;
}

//------------------------------------------------------------------------------
/**
*/
bool
ActionMap::IsRemoved(ActionId action) const
{
    if (action == InvalidAction || action >= (IndexT)this->actions.Size())
        return true;

    return this->actions[action].removed;
}

//------------------------------------------------------------------------------
/**
*/
void
ActionMap::AddBinding(ActionId action, SourceType source, IndexT code, Input::Modifier::Code mods, float scale)
{
    n_assert(this->isOpen);

    if (action == InvalidAction || action >= (IndexT)this->actions.Size())
        return;

    ActionEntry& entry = this->actions[action];
    if (entry.numBindings >= MaxBindingsPerAction)
    {
        n_warning("Action %s already holds the most bindings it can\n", entry.name.Value());
        return;
    }

    ActionBinding binding;
    binding.source = source;
    binding.code = code;
    binding.mods = mods;
    binding.scale = scale;

    this->bindings[action * MaxBindingsPerAction + entry.numBindings] = binding;
    entry.numBindings++;
}

//------------------------------------------------------------------------------
/**
*/
bool
ActionMap::SetBinding(ActionId action, IndexT bindingIndex, SourceType source, IndexT code, Input::Modifier::Code mods, float scale)
{
    n_assert(this->isOpen);

    if (action == InvalidAction || action >= (IndexT)this->actions.Size())
        return false;

    const ActionEntry& entry = this->actions[action];
    if (bindingIndex < 0 || bindingIndex >= entry.numBindings)
        return false;

    ActionBinding& binding = this->bindings[action * MaxBindingsPerAction + bindingIndex];
    binding.source = source;
    binding.code = code;
    binding.mods = mods;
    binding.scale = scale;
    return true;
}

//------------------------------------------------------------------------------
/**
*/
bool
ActionMap::RemoveBinding(ActionId action, IndexT bindingIndex)
{
    n_assert(this->isOpen);

    if (action == InvalidAction || action >= (IndexT)this->actions.Size())
        return false;

    ActionEntry& entry = this->actions[action];
    if (bindingIndex < 0 || bindingIndex >= entry.numBindings)
        return false;

    const IndexT base = action * MaxBindingsPerAction;
    for (IndexT b = bindingIndex; b < entry.numBindings - 1; b++)
        this->bindings[base + b] = this->bindings[base + b + 1];

    this->bindings[base + entry.numBindings - 1] = ActionBinding();
    entry.numBindings--;
    return true;
}

//------------------------------------------------------------------------------
/**
*/
void
ActionMap::ClearBindings(ActionId action)
{
    n_assert(this->isOpen);

    if (action == InvalidAction || action >= (IndexT)this->actions.Size())
        return;

    ActionEntry& entry = this->actions[action];
    for (IndexT b = 0; b < entry.numBindings; b++)
    {
        this->bindings[action * MaxBindingsPerAction + b] = ActionBinding();
    }
    entry.numBindings = 0;
}

//------------------------------------------------------------------------------
/**
*/
ActionId
ActionMap::FindAction(const Util::String& name) const
{
    const Util::StringAtom atom(name);
    if (!this->actionIndex.Contains(atom))
        return InvalidIndex;
    return this->actionIndex[atom];
}

//------------------------------------------------------------------------------
/**
*/
SizeT
ActionMap::GetNumActions() const
{
    return this->actions.Size();
}

//------------------------------------------------------------------------------
/**
*/
const ActionEntry&
ActionMap::GetAction(ActionId action) const
{
    n_assert2(action != InvalidIndex && action < (IndexT)this->actions.Size(), "ActionMap::GetAction(): invalid action!");
    return this->actions[action];
}

//------------------------------------------------------------------------------
/**
*/
const ActionBinding&
ActionMap::GetBinding(ActionId action, IndexT bindingIndex) const
{
    n_assert2(action != InvalidIndex && action < (IndexT)this->actions.Size(), "ActionMap::GetBinding(): invalid action!");
    n_assert2(bindingIndex >= 0 && bindingIndex < this->actions[action].numBindings, "ActionMap::GetBinding(): invalid binding index!");
    return this->bindings[action * MaxBindingsPerAction + bindingIndex];
}

//------------------------------------------------------------------------------
/**
*/
IndexT
ActionMap::GetBindingCount(ActionId action) const
{
    if (action == InvalidIndex || action >= (IndexT)this->actions.Size())
        return 0;

    return this->actions[action].numBindings;
}

//------------------------------------------------------------------------------
/**
*/
void
ActionMap::SetPlayerDevice(IndexT playerIndex, DeviceType device, IndexT deviceIndex)
{
    n_assert(playerIndex >= 0 && playerIndex < MaxPlayers);

    this->players[playerIndex].numDevices = 0;
    this->AddPlayerDevice(playerIndex, device, deviceIndex);
}

//------------------------------------------------------------------------------
/**
*/
bool
ActionMap::AddPlayerDevice(IndexT playerIndex, DeviceType device, IndexT deviceIndex)
{
    n_assert(playerIndex >= 0 && playerIndex < MaxPlayers);

    PlayerSlot& slot = this->players[playerIndex];
    if (slot.numDevices >= MaxDevicesPerPlayer)
        return false;

    slot.devices[slot.numDevices].device = device;
    slot.devices[slot.numDevices].deviceIndex = deviceIndex;
    slot.numDevices++;
    return true;
}

//------------------------------------------------------------------------------
/**
*/
DeviceType
ActionMap::GetPlayerDevice(IndexT playerIndex) const
{
    if (playerIndex < 0 || playerIndex >= MaxPlayers)
        return InvalidDevice;

    if (this->players[playerIndex].numDevices == 0)
        return InvalidDevice;
    return this->players[playerIndex].devices[0].device;
}

//------------------------------------------------------------------------------
/**
*/
bool
ActionMap::PlayerHasDevice(IndexT playerIndex, DeviceType device) const
{
    if (playerIndex < 0 || playerIndex >= MaxPlayers)
        return false;

    const PlayerSlot& slot = this->players[playerIndex];
    for (IndexT i = 0; i < slot.numDevices; i++)
    {
        if (slot.devices[i].device == device)
            return true;
    }
    return false;
}

//------------------------------------------------------------------------------
/**
*/
IndexT
ActionMap::GetPlayerDeviceIndex(IndexT playerIndex, DeviceType device) const
{
    n_assert(playerIndex >= 0 && playerIndex < MaxPlayers);

    const PlayerSlot& slot = this->players[playerIndex];
    for (IndexT i = 0; i < slot.numDevices; i++)
    {
        if (slot.devices[i].device == device)
            return slot.devices[i].deviceIndex;
    }
    return InvalidIndex;
}

//------------------------------------------------------------------------------
/**
*/
SourceType
ActionMap::SourceFromString(const Util::String& str)
{
    if (str == "key")             return KeySource;
    if (str == "mouseButton")     return MouseButtonSource;
    if (str == "gamepadButton")   return GamePadButtonSource;
    if (str == "gamepadAxis")     return GamePadAxisSource;
    if (str == "mouseMove")       return MouseMoveSource;
    if (str == "mouseWheel")      return MouseWheelSource;
    return InvalidSource;
}

//------------------------------------------------------------------------------
/**
*/
Util::String
ActionMap::SourceToString(SourceType source)
{
    switch (source)
    {
        case KeySource:           return "key";
        case MouseButtonSource:   return "mouseButton";
        case GamePadButtonSource: return "gamepadButton";
        case GamePadAxisSource:   return "gamepadAxis";
        case MouseMoveSource:     return "mouseMove";
        case MouseWheelSource:    return "mouseWheel";
        default:                  return "";
    }
}

//------------------------------------------------------------------------------
/**
*/
DeviceType
ActionMap::DeviceFromString(const Util::String& str)
{
    if (str == "keyboardmouse")   return KeyboardMouseDevice;
    if (str == "gamepad")         return GamePadDevice;
    return InvalidDevice;
}

//------------------------------------------------------------------------------
/**
*/
Util::String
ActionMap::DeviceToString(DeviceType device)
{
    switch (device)
    {
        case KeyboardMouseDevice: return "keyboardmouse";
        case GamePadDevice:       return "gamepad";
        default:                  return "";
    }
}

//------------------------------------------------------------------------------
/**
*/
ActionKind
ActionMap::KindFromString(const Util::String& str)
{
    if (str == "analog")  return AnalogAction;
    if (str == "digital") return DigitalAction;
    return DigitalAction;
}

//------------------------------------------------------------------------------
/**
*/
Util::String
ActionMap::KindToString(ActionKind kind)
{
    return kind == AnalogAction ? "analog" : "digital";
}

//------------------------------------------------------------------------------
/**
    A binding's code as the name the file writes it with. The code comes from the code set its source uses.
*/
Util::String
ActionMap::CodeToString(SourceType source, IndexT code)
{
    switch (source)
    {
        case KeySource:           return Key::ToString((Key::Code)code);
        case MouseButtonSource:   return MouseButton::ToString((MouseButton::Code)code);
        case GamePadButtonSource: return GamePad::ButtonAsString((GamePad::Button)code);
        case GamePadAxisSource:   return GamePad::AxisAsString((GamePad::Axis)code);
        case MouseMoveSource:     return code == 1 ? "y" : "x";
        case MouseWheelSource:    return "wheel";
        default:                  return "";
    }
}

//------------------------------------------------------------------------------
/**
*/
IndexT
ActionMap::CodeFromString(SourceType source, const Util::String& str)
{
    switch (source)
    {
        case KeySource:
            return Key::IsValid(str) ? (IndexT)Key::FromString(str) : InvalidIndex;
        case MouseButtonSource:
            return MouseButton::IsValid(str) ? (IndexT)MouseButton::FromString(str) : InvalidIndex;
        case GamePadButtonSource:
            return (IndexT)GamePad::ButtonFromString(str);
        case GamePadAxisSource:
            return (IndexT)GamePad::AxisFromString(str);
        case MouseMoveSource:
            return str == "y" ? 1 : 0;
        case MouseWheelSource:
            return 0;
        default:
            return InvalidIndex;
    }
}

//------------------------------------------------------------------------------
/**
    Read one file and put it over the map as it is now.

    An action the file has and the map does not is a new action. An action both have keeps its id and takes
    the file's bindings. This is why the second file is an override and not a definition.

    Return the number of actions the file applied, so the caller can tell a file it read from a file that was
    not there.
*/
IndexT
ActionMap::ReadFile(const Util::String& path)
{
    if (path.IsEmpty())
        return 0;

    const IO::URI uri(path);
    if (!IO::FileExists(uri))
        return 0;

    Ptr<IO::Stream> stream = IO::CreateStream(uri);
    if (!stream.isvalid())
    {
        n_warning("Could not open the keymap file %s\n", path.AsCharPtr());
        return 0;
    }

    stream->SetAccessMode(IO::Stream::ReadAccess);
    if (!stream->Open())
    {
        n_warning("Could not read the keymap file %s\n", path.AsCharPtr());
        return 0;
    }

    Ptr<IO::JsonReader> reader = IO::JsonReader::Create();
    reader->SetStream(stream);
    if (!reader->Open())
    {
        n_warning("Keymap file %s not a valid json!\n", path.AsCharPtr());
        if (stream->IsOpen())
            stream->Close();
        return 0;
    }

    reader->SetToRoot();

    IndexT appliedPlayers = 0;
    if (reader->SetToNode("players") && reader->SetToFirstChild())
    {
        do
        {
            if (!reader->IsObject())
                continue;

            const IndexT player = reader->GetInt("player");
            if (player < 0 || player >= MaxPlayers)
            {
                n_warning("Keymap file %s has a player outside the players the map holds\n", path.AsCharPtr());
                continue;
            }

            // The file's devices replace the ones the slot had, the same way a file's bindings replace an
            // action's bindings
            this->players[player].numDevices = 0;

            IndexT slotDevices = 0;
            if (reader->HasAttr("devices") && reader->SetToNode("devices") && reader->SetToFirstChild())
            {
                do
                {
                    if (!reader->IsObject())
                        continue;

                    const DeviceType device = DeviceFromString(reader->GetString("device"));
                    if (device == InvalidDevice)
                    {
                        n_warning("Keymap file %s has a player with an unknown device: %s\n", path.AsCharPtr(), reader->GetString("device").AsCharPtr());
                        continue;
                    }

                    // deviceIndex is the game pad slot. The keyboard and mouse always use 0, because the input
                    // server has one of each
                    const IndexT deviceIndex = reader->GetOptInt("deviceIndex", player);

                    if (!this->AddPlayerDevice(player, device, device == GamePadDevice ? deviceIndex : 0))
                    {
                        n_warning("Keymap file %s has more devices on player %d than the map holds\n",
                            path.AsCharPtr(), (int)player);
                        break;
                    }
                    slotDevices++;
                }
                while (reader->SetToNextChild());

                // SetToNextChild left the reader on the devices node, so step back to the player before the
                // next player is read
                reader->SetToParent();
            }
            else if (reader->HasAttr("device"))
            {
                // A player with one device can write it as a single name
                const DeviceType device = DeviceFromString(reader->GetString("device"));
                if (device == InvalidDevice)
                {
                    n_warning("Keymap file %s has a player with an unknown device: %s\n",
                        path.AsCharPtr(), reader->GetString("device").AsCharPtr());
                    continue;
                }

                const IndexT deviceIndex = reader->GetOptInt("deviceIndex", player);
                this->AddPlayerDevice(player, device, device == GamePadDevice ? deviceIndex : 0);
                slotDevices++;
            }

            if (slotDevices > 0)
                appliedPlayers++;
        }
        while (reader->SetToNextChild());
    }

    reader->SetToRoot();

    IndexT appliedActions = 0;
    if (reader->SetToNode("actions") && reader->SetToFirstChild())
    {
        do
        {
            if (!reader->IsObject())
                continue;

            const Util::String name = reader->GetCurrentNodeName();
            const ActionKind kind = KindFromString(reader->GetOptString("kind", "digital"));
            const float deadzone = reader->GetOptFloat("deadzone", kind == AnalogAction ? 0.15f : 0.0f);
            const float sensitivity = reader->GetOptFloat("sensitivity", 1.0f);

            ActionId action = this->FindAction(name);
            if (action == InvalidAction)
            {
                action = this->Register(name, kind, deadzone);
                if (action == InvalidAction)
                    continue;
            }

            ActionEntry& entry = this->actions[action];
            entry.kind = kind;
            entry.deadzone = deadzone;
            entry.sensitivity = sensitivity;

            // The file's bindings replace what the map had, so start the block from the beginning
            entry.numBindings = 0;

            if (reader->HasAttr("bindings") && reader->SetToNode("bindings") && reader->SetToFirstChild())
            {
                do
                {
                    if (!reader->IsObject())
                        continue;

                    const SourceType source = SourceFromString(reader->GetString("source"));
                    if (source == InvalidSource)
                    {
                        n_warning("Keymap file %s has an unknown source: %s\n",
                            path.AsCharPtr(), reader->GetString("source").AsCharPtr());
                        continue;
                    }

                    const IndexT code = CodeFromString(source, reader->GetString("code"));
                    if (code == InvalidIndex)
                    {
                        n_warning("Keymap file %s has a code that is not one on %s: %s\n",
                            path.AsCharPtr(), SourceToString(source).AsCharPtr(), reader->GetString("code").AsCharPtr());
                        continue;
                    }

                    // A mouse move or a wheel only answers with a value, so a digital action cannot use one
                    if (kind == DigitalAction && (source == MouseMoveSource || source == MouseWheelSource))
                    {
                        n_warning("Keymap file %s has a digital action bound to %s, which only answers as an analog\n",
                            path.AsCharPtr(), SourceToString(source).AsCharPtr());
                        continue;
                    }

                    if (entry.numBindings >= MaxBindingsPerAction)
                    {
                        n_warning("Action %s in %s has more bindings than the map holds\n",
                            name.AsCharPtr(), path.AsCharPtr());
                        break;
                    }

                    ActionBinding binding;
                    binding.source = source;
                    binding.code = code;
                    binding.scale = reader->GetOptFloat("scale", 1.0f);

                    // The modifiers are one string, such as "ctrl+shift". SetToNode cannot read an attribute,
                    // because an attribute has no children, so read it with HasAttr
                    if (reader->HasAttr("mods"))
                    {
                        const Array<String> tokens = reader->GetString("mods").Tokenize("+");
                        for (IndexT i = 0; i < tokens.Size(); i++)
                        {
                            binding.mods |= Input::Modifier::FromString(tokens[i]);
                        }
                    }

                    this->bindings[action * MaxBindingsPerAction + entry.numBindings] = binding;
                    entry.numBindings++;
                }
                while (reader->SetToNextChild());
            }

            // SetToNextChild already moved back to the bindings node when the loop ended, so step back to the
            // action here
            reader->SetToParent();

            appliedActions++;
        }
        while (reader->SetToNextChild());
    }

    // Closing the reader also closes the stream
    reader->Close();

    if (appliedPlayers > 0 || appliedActions > 0)
        n_warning("Read %d actions from %s\n", (int)appliedActions, path.AsCharPtr());

    return appliedActions;
}

//------------------------------------------------------------------------------
/**
    Read the definitions, then the player's file over them.

    An action only the definitions have keeps the bindings the definitions gave it. An action the player's
    file also has takes that file's bindings.

    A name the map does not have answers with InvalidAction, so a caller that resolves a name must check it. A
    reload only adds actions at the end, so an id you keep is still the same action.
*/
bool
ActionMap::Load()
{
    if (!this->isOpen)
        return false;

    const IndexT applied = this->ReadFile(this->defaultPath) + this->ReadFile(this->userPath);
    return applied > 0;
}

//------------------------------------------------------------------------------
/**
*/
bool
ActionMap::LoadFrom(const Util::String& path)
{
    if (!this->isOpen)
        return false;

    return this->ReadFile(path) > 0;
}

//------------------------------------------------------------------------------
/**
*/
bool
ActionMap::Save()
{
    return this->SaveTo(this->userPath);
}

//------------------------------------------------------------------------------
/**
*/
bool
ActionMap::SaveTo(const Util::String& path)
{
    if (!this->isOpen || path.IsEmpty())
        return false;

    const IO::URI uri(path);
    IO::EnsureDirectoriesForFile(uri);

    Ptr<IO::Stream> stream = IO::CreateStream(uri);
    if (!stream.isvalid())
    {
        n_warning("Could not open the keymap file %s for writing\n", path.AsCharPtr());
        return false;
    }

    stream->SetAccessMode(IO::Stream::WriteAccess);
    if (!stream->Open())
    {
        n_warning("Could not write the keymap file %s\n", path.AsCharPtr());
        return false;
    }

    Ptr<IO::JsonWriter> writer = IO::JsonWriter::Create();
    writer->SetStream(stream);
    if (!writer->Open())
    {
        n_warning("Could not write the keymap file %s\n", path.AsCharPtr());
        if (stream->IsOpen())
            stream->Close();
        return false;
    }

    // The writer starts inside the document object, so add the version and the two sections to it
    writer->Add(1, "version");

    writer->BeginArray("players");
    for (IndexT p = 0; p < MaxPlayers; p++)
    {
        const PlayerSlot& slot = this->players[p];

        writer->BeginObject();
        writer->Add((int)p, "player");

        writer->BeginArray("devices");
        for (IndexT i = 0; i < slot.numDevices; i++)
        {
            writer->BeginObject();
            writer->Add(DeviceToString(slot.devices[i].device), "device");
            writer->Add((int)slot.devices[i].deviceIndex, "deviceIndex");
            writer->End();
        }
        writer->End();

        writer->End();
    }
    writer->End();

    writer->BeginObject("actions");
    IndexT written = 0;
    for (IndexT a = 0; a < this->actions.Size(); a++)
    {
        const ActionEntry& entry = this->actions[a];

        // A removed action is not written, so the file comes back without it on the next read
        if (entry.removed)
            continue;

        written++;

        writer->BeginObject(entry.name.Value());
        writer->Add(KindToString(entry.kind), "kind");
        writer->Add(entry.deadzone, "deadzone");
        writer->Add(entry.sensitivity, "sensitivity");

        writer->BeginArray("bindings");
        for (IndexT b = 0; b < entry.numBindings; b++)
        {
            const ActionBinding& binding = this->bindings[a * MaxBindingsPerAction + b];

            writer->BeginObject();
            writer->Add(SourceToString(binding.source), "source");
            writer->Add(CodeToString(binding.source, binding.code), "code");
            writer->Add(Input::Modifier::ToString(binding.mods), "mods");
            writer->Add(binding.scale, "scale");
            writer->End();
        }
        writer->End();

        writer->End();
    }
    writer->End();

    // The writer writes the document to the stream when it closes, and closes the stream with it
    writer->Close();

    n_warning("Wrote %d actions to %s\n", (int)written, path.AsCharPtr());

    return true;
}

//------------------------------------------------------------------------------
/**
    What one binding answers for one player this frame. A binding only answers for a player who has that
    device, so a pad binding answers nothing for a player on the keyboard.

    The mouse movement comes from the handler, with the sign the handler built it with. That sign depends on
    which event path the window took. A binding's scale can turn it into the direction the game wants.
*/
float
ActionMap::ReadBinding(const ActionEntry& action, const ActionBinding& binding, IndexT playerIndex,
    const Ptr<Input::Keyboard>& keyboard, const Ptr<Input::Mouse>& mouse, const Ptr<Input::GamePad>& gamePad,
    bool& outDown, bool& outUp) const
{
    outDown = false;
    outUp = false;

    switch (binding.source)
    {
        case KeySource:
            if (!this->PlayerHasDevice(playerIndex, KeyboardMouseDevice) || !keyboard.isvalid())
                return 0.0f;
            if (!keyboard->KeyPressed((Input::Key::Code)binding.code))
                return 0.0f;
            if (binding.mods != Input::Modifier::NoModifier && !keyboard->ModifierDown(binding.mods))
                return 0.0f;
            outDown = keyboard->KeyDown((Input::Key::Code)binding.code);
            outUp = keyboard->KeyUp((Input::Key::Code)binding.code);
            return binding.scale;

        case MouseButtonSource:
            if (!this->PlayerHasDevice(playerIndex, KeyboardMouseDevice) || !mouse.isvalid())
                return 0.0f;
            if (!mouse->ButtonPressed((Input::MouseButton::Code)binding.code))
                return 0.0f;
            outDown = mouse->ButtonDown((Input::MouseButton::Code)binding.code);
            outUp = mouse->ButtonUp((Input::MouseButton::Code)binding.code);
            return binding.scale;

        case GamePadButtonSource:
            if (!this->PlayerHasDevice(playerIndex, GamePadDevice) || !gamePad.isvalid() || !gamePad->IsConnected())
                return 0.0f;
            if (!gamePad->ButtonPressed((GamePad::Button)binding.code))
                return 0.0f;
            outDown = gamePad->ButtonDown((GamePad::Button)binding.code);
            outUp = gamePad->ButtonUp((GamePad::Button)binding.code);
            return binding.scale;

        case GamePadAxisSource:
            if (!this->PlayerHasDevice(playerIndex, GamePadDevice) || !gamePad.isvalid() || !gamePad->IsConnected())
                return 0.0f;
            return gamePad->GetAxisValue((GamePad::Axis)binding.code) * binding.scale;

        case MouseMoveSource:
            if (!this->PlayerHasDevice(playerIndex, KeyboardMouseDevice) || !mouse.isvalid())
                return 0.0f;
            return (binding.code == 1 ? mouse->GetMovement().y : mouse->GetMovement().x) * action.sensitivity * binding.scale;

        case MouseWheelSource:
            if (!this->PlayerHasDevice(playerIndex, KeyboardMouseDevice) || !mouse.isvalid())
                return 0.0f;
            return ((mouse->WheelForward() ? 1.0f : 0.0f) - (mouse->WheelBackward() ? 1.0f : 0.0f)) * action.sensitivity * binding.scale;

        default:
            return 0.0f;
    }
}

//------------------------------------------------------------------------------
/**
    Build this frame's state. The player loop is outside the action loop, because one player's device is read
    once and used for every action. The state uses the same stride as the reads.
*/
void
ActionMap::Evaluate()
{
    if (!this->isOpen || !Input::InputServer::HasInstance())
        return;

    Input::InputServer* server = Input::InputServer::Instance();
    const Ptr<Input::Keyboard>& keyboard = server->GetDefaultKeyboard();
    const Ptr<Input::Mouse>& mouse = server->GetDefaultMouse();

    for (IndexT p = 0; p < MaxPlayers; p++)
    {
        // The pad a player reads is the slot the player names, which is not always the player number
        const IndexT padIndex = this->GetPlayerDeviceIndex(p, GamePadDevice);
        const Ptr<Input::GamePad> gamePad =
            (padIndex != InvalidIndex && padIndex < (IndexT)server->GetMaxNumLocalPlayers()) ? server->GetDefaultGamePad(padIndex) : nullptr;

        for (IndexT a = 0; a < this->actions.Size(); a++)
        {
            const ActionEntry& action = this->actions[a];

            // A removed action keeps its slot so the ids after it stay, but it answers for nothing
            if (action.removed)
                continue;

            ActionState& state = this->states[p * MaxActions + a];
            ActionPrev& previous = this->prev[p * MaxActions + a];

            float value = 0.0f;
            bool anyDown = false;
            bool anyUp = false;
            for (IndexT b = 0; b < action.numBindings; b++)
            {
                bool bindingDown = false;
                bool bindingUp = false;
                float bindingValue = this->ReadBinding(action, this->bindings[a * MaxBindingsPerAction + b], p, keyboard, mouse, gamePad, bindingDown, bindingUp);

                // Only a binding that answered this frame can report an edge. A binding on another player's
                // device did not take part
                if (bindingValue != 0.0f)
                {
                    value += bindingValue;
                    anyDown |= bindingDown;
                    anyUp |= bindingUp;
                }
            }

            if (Math::abs(value) < action.deadzone)
                value = 0.0f;

            // A digital action answers with the direction it is in, not with the sum of the bindings that
            // happened to be held at the same time
            if (action.kind == DigitalAction)
            {
                if (value > 0.0f)
                    value = 1.0f;
                else if (value < 0.0f)
                    value = -1.0f;
            }

            const bool held = value != 0.0f;

            // Use the device's own edge when it has one. A source with no edge flags answers with the change
            // of its value. Do not use the change in the frame after a device edge, because the keyboard still
            // holds its pressed state there, and the same release would count twice
            state.value = value;
            state.held = held;
            state.down = anyDown || (held && !previous.held && !previous.edge);
            state.released = anyUp || (!held && previous.held && !previous.edge);

            previous.held = held;
            previous.edge = anyDown || anyUp;

            if (state.down)
                this->lastPlayer[a] = p;
        }
    }
}

//------------------------------------------------------------------------------
/**
    The state entry for one action and one player. The reads below take one field of the same entry.
*/
const ActionState&
ActionMap::GetState(ActionId action, IndexT playerIndex) const
{
    n_assert2(action != InvalidIndex && action < (IndexT)this->actions.Size(), "ActionMap::GetState(): invalid action!");
    n_assert2(playerIndex >= 0 && playerIndex < MaxPlayers, "ActionMap::GetState(): invalid player!");

    return this->states[playerIndex * MaxActions + action];
}

//------------------------------------------------------------------------------
/**
*/
bool
ActionMap::IsHeld(ActionId action, IndexT playerIndex) const
{
    if (action == InvalidIndex || action >= (IndexT)this->actions.Size())
        return false;
    if (playerIndex < 0 || playerIndex >= MaxPlayers)
        return false;

    return this->states[playerIndex * MaxActions + action].held;
}

//------------------------------------------------------------------------------
/**
*/
bool
ActionMap::IsPressed(ActionId action, IndexT playerIndex) const
{
    if (action == InvalidIndex || action >= (IndexT)this->actions.Size())
        return false;
    if (playerIndex < 0 || playerIndex >= MaxPlayers)
        return false;

    return this->states[playerIndex * MaxActions + action].down;
}

//------------------------------------------------------------------------------
/**
*/
bool
ActionMap::IsReleased(ActionId action, IndexT playerIndex) const
{
    if (action == InvalidIndex || action >= (IndexT)this->actions.Size())
        return false;
    if (playerIndex < 0 || playerIndex >= MaxPlayers)
        return false;

    return this->states[playerIndex * MaxActions + action].released;
}

//------------------------------------------------------------------------------
/**
*/
float
ActionMap::GetValue(ActionId action, IndexT playerIndex) const
{
    if (action == InvalidIndex || action >= (IndexT)this->actions.Size())
        return 0.0f;
    if (playerIndex < 0 || playerIndex >= MaxPlayers)
        return 0.0f;

    return this->states[playerIndex * MaxActions + action].value;
}

//------------------------------------------------------------------------------
/**
    Two actions as one axis. A key answers with 1 and a stick with its deadzoned value, so one call works for
    both.
*/
float
ActionMap::GetAxis(ActionId negativeAction, ActionId positiveAction, IndexT playerIndex) const
{
    return this->GetValue(positiveAction, playerIndex) - this->GetValue(negativeAction, playerIndex);
}

//------------------------------------------------------------------------------
/**
*/
Math::vec2
ActionMap::GetAxis2(ActionId negativeX, ActionId positiveX, ActionId negativeY, ActionId positiveY, IndexT playerIndex) const
{
    return Math::vec2(this->GetAxis(negativeX, positiveX, playerIndex), this->GetAxis(negativeY, positiveY, playerIndex));
}

//------------------------------------------------------------------------------
/**
*/
IndexT
ActionMap::GetLastActionPlayer(ActionId action) const
{
    if (action == InvalidIndex || action >= (IndexT)this->actions.Size())
        return InvalidIndex;

    return this->lastPlayer[action];
}

} // namespace Input
//------------------------------------------------------------------------------
