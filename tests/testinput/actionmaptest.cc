//------------------------------------------------------------------------------
//  @file testinput/actionmaptest.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "stdneb.h"

#include "actionmaptest.h"
#include "input/actionmap.h"
#include "input/inputserver.h"
#include "io/ioserver.h"
#include "io/stream.h"
#include "io/uri.h"

using namespace Input;

namespace Test
{
__ImplementClass(Test::ActionMapTest, 'AMTS', Test::TestCase);

//------------------------------------------------------------------------------
/**
    One frame as the input server runs it: the frame begins, the event is put in, the devices are polled and
    the map is built, and the frame ends. An event is optional, because a frame with no event still moves the
    edges.
*/
static void
RunFrame(Input::InputServer* server, const Input::InputEvent& event)
{
    server->BeginFrame();

    if (event.GetType() != Input::InputEvent::InvalidType)
        server->PutEvent(event);

    server->OnFrame();
    server->EndFrame();
}

//------------------------------------------------------------------------------
/**
    An event with nothing on it, which RunFrame reads as no event.
*/
static Input::InputEvent
NoEvent()
{
    return Input::InputEvent();
}

//------------------------------------------------------------------------------
/**
*/
static Input::InputEvent
KeyEvent(Input::InputEvent::Type type, Input::Key::Code key)
{
    Input::InputEvent event;
    event.SetType(type);
    event.SetKey(key);
    return event;
}

//------------------------------------------------------------------------------
/**
*/
static Input::InputEvent
WheelEvent(Input::InputEvent::Type type)
{
    Input::InputEvent event;
    event.SetType(type);
    return event;
}

//------------------------------------------------------------------------------
/**
*/
static void
RemoveFile(const Util::String& path)
{
    const IO::URI uri(path);
    if (IO::FileExists(uri))
        IO::DeleteFile(uri);
}

//------------------------------------------------------------------------------
/**
*/
static bool
WriteFile(const Util::String& path, const Util::String& text)
{
    const IO::URI uri(path);
    IO::EnsureDirectoriesForFile(uri);

    Ptr<IO::Stream> stream = IO::CreateStream(uri);
    if (!stream.isvalid())
        return false;

    stream->SetAccessMode(IO::Stream::WriteAccess);
    if (!stream->Open())
        return false;

    stream->Write(text.AsCharPtr(), (IO::Stream::Size)text.Length());
    stream->Close();
    return true;
}

//------------------------------------------------------------------------------
/**
*/
void
ActionMapTest::Run()
{
    Ptr<Input::InputServer> server = Input::InputServer::Create();
    server->Open();

    Input::ActionMap* map = Input::ActionMap::Instance();

    // The definitions file gives the actions their names, so nothing here registers one.
    const Util::String defaultPath = "temp:actionmap-test-default.json";
    const Util::String userPath = "temp:actionmap-test-user.json";

    // A file left from a previous run would be read by the first Load, so start from nothing
    RemoveFile(defaultPath);
    RemoveFile(userPath);

    map->SetDefaultPath(defaultPath);
    map->SetUserPath(userPath);

    VERIFY(WriteFile(defaultPath,
        "{"
        "  \"players\": ["
        "    { \"player\": 0, \"devices\": [ { \"device\": \"keyboardmouse\" } ] },"
        "    { \"player\": 1, \"devices\": [ { \"device\": \"gamepad\", \"deviceIndex\": 0 } ] }"
        "  ],"
        "  \"actions\": {"
        "    \"Interact\": { \"kind\": \"digital\", \"bindings\": [ { \"source\": \"key\", \"code\": \"E\" } ] },"
        "    \"Forward\": { \"kind\": \"digital\", \"bindings\": [ { \"source\": \"key\", \"code\": \"W\" } ] },"
        "    \"Backward\": { \"kind\": \"digital\", \"bindings\": [ { \"source\": \"key\", \"code\": \"S\" } ] },"
        "    \"Zoom\": { \"kind\": \"analog\", \"deadzone\": 1.5, \"bindings\": [ { \"source\": \"mouseWheel\", \"code\": \"wheel\" } ] }"
        "  }"
        "}"));

    VERIFY(map->Load());
    VERIFY(map->GetNumActions() == 4);

    const Input::ActionId interact = map->FindAction("Interact");
    const Input::ActionId forward = map->FindAction("Forward");
    const Input::ActionId backward = map->FindAction("Backward");
    const Input::ActionId zoom = map->FindAction("Zoom");

    VERIFY(interact != Input::InvalidAction);
    VERIFY(map->FindAction("Nothing") == Input::InvalidAction);

    // The kind and the deadzone came from the file
    VERIFY(map->GetAction(interact).kind == Input::DigitalAction);
    VERIFY(map->GetAction(interact).deadzone == 0.0f);
    VERIFY(map->GetAction(zoom).kind == Input::AnalogAction);
    VERIFY(map->GetAction(zoom).deadzone == 1.5f);

    // A read on an action the map does not have answers with nothing, rather than reading outside the state
    VERIFY(!Input::IsActionHeld(Input::InvalidAction, 0));
    VERIFY(Input::GetActionValue(Input::InvalidAction, 0) == 0.0f);

    // The frame the key goes down is the frame the action is pressed in
    RunFrame(server, KeyEvent(Input::InputEvent::KeyDown, Input::Key::E));
    VERIFY(Input::IsActionPressed(interact, 0));
    VERIFY(Input::IsActionHeld(interact, 0));
    VERIFY(!Input::IsActionReleased(interact, 0));
    VERIFY(Input::GetLastActionPlayer(interact) == 0);

    // A frame that only keeps the key held has no edge
    RunFrame(server, NoEvent());
    VERIFY(!Input::IsActionPressed(interact, 0));
    VERIFY(Input::IsActionHeld(interact, 0));
    VERIFY(!Input::IsActionReleased(interact, 0));

    // The frame the key comes up is the other edge. The keyboard keeps the pressed state for that frame, the
    // way the engine reads keys today, so the held state goes in the frame after
    RunFrame(server, KeyEvent(Input::InputEvent::KeyUp, Input::Key::E));
    VERIFY(Input::IsActionReleased(interact, 0));
    VERIFY(Input::IsActionHeld(interact, 0));

    RunFrame(server, NoEvent());
    VERIFY(!Input::IsActionHeld(interact, 0));
    VERIFY(!Input::IsActionReleased(interact, 0));

    // Two actions as one axis
    RunFrame(server, KeyEvent(Input::InputEvent::KeyDown, Input::Key::W));
    VERIFY(Input::GetAxis(backward, forward, 0) == 1.0f);

    RunFrame(server, KeyEvent(Input::InputEvent::KeyDown, Input::Key::S));
    VERIFY(Input::GetAxis(backward, forward, 0) == 0.0f);

    RunFrame(server, KeyEvent(Input::InputEvent::KeyUp, Input::Key::W));
    VERIFY(Input::GetAxis(backward, forward, 0) == 0.0f);

    RunFrame(server, NoEvent());
    VERIFY(Input::GetAxis(backward, forward, 0) == -1.0f);

    // A binding only answers for a player who has that device. Player 0 is the keyboard and mouse and player 1
    // is a pad, so a key does not answer for player 1
    RunFrame(server, NoEvent());
    VERIFY(map->GetPlayerDevice(0) == Input::KeyboardMouseDevice);
    VERIFY(map->GetPlayerDevice(1) == Input::GamePadDevice);
    VERIFY(map->GetPlayerDeviceIndex(1, Input::GamePadDevice) == 0);
    VERIFY(map->GetPlayerDeviceIndex(0, Input::GamePadDevice) == InvalidIndex);
    VERIFY(Input::IsActionHeld(backward, 0));
    VERIFY(!Input::IsActionHeld(backward, 1));

    // The deadzone: one wheel click is 1.0, which is inside the 1.5 the file has
    RunFrame(server, WheelEvent(Input::InputEvent::MouseWheelForward));
    VERIFY(Input::GetActionValue(zoom, 0) == 0.0f);
    VERIFY(!Input::IsActionHeld(zoom, 0));

    // The player file goes over the definitions. This is the file a player would edit. Player 0 writes its one
    // device as a single name, which is the short form the reader also takes
    VERIFY(WriteFile(userPath,
        "{"
        "  \"players\": ["
        "    { \"player\": 0, \"device\": \"gamepad\", \"deviceIndex\": 0 },"
        "    { \"player\": 1, \"devices\": [ { \"device\": \"keyboardmouse\" } ] }"
        "  ],"
        "  \"actions\": {"
        "    \"Interact\": { \"kind\": \"digital\", \"bindings\": [ { \"source\": \"key\", \"code\": \"Q\", \"mods\": \"ctrl\" } ] },"
        "    \"Jump\": { \"kind\": \"digital\", \"bindings\": [ { \"source\": \"key\", \"code\": \"Space\" } ] },"
        "    \"Zoom\": { \"kind\": \"analog\", \"deadzone\": 0.5, \"bindings\": [ { \"source\": \"mouseWheel\", \"code\": \"wheel\" } ] }"
        "  }"
        "}"));

    VERIFY(map->Load());

    // The player mapping came from the file, so the keyboard is now player 1 and the pad is player 0
    VERIFY(map->GetPlayerDevice(0) == Input::GamePadDevice);
    VERIFY(map->GetPlayerDevice(1) == Input::KeyboardMouseDevice);

    // An action both files have keeps its id and takes the player file's binding and deadzone. The definitions
    // still hold the actions the player file does not name, so the map has the four it read plus the one only
    // the player file has
    VERIFY(map->FindAction("Interact") == interact);
    VERIFY(map->GetNumActions() == 5);
    VERIFY(map->GetBinding(interact, 0).code == (IndexT)Input::Key::Q);
    VERIFY(map->GetBinding(interact, 0).mods == Input::Modifier::ControlModifier);
    VERIFY(map->GetAction(zoom).deadzone == 0.5f);

    // An action only the player file has is a new one, and it goes at the end, so ids stay put
    const Input::ActionId jump = map->FindAction("Jump");
    VERIFY(jump != Input::InvalidAction);
    VERIFY(jump > zoom);

    // The wheel now answers, because the player file's deadzone is outside it
    RunFrame(server, WheelEvent(Input::InputEvent::MouseWheelBackward));
    VERIFY(Input::GetActionValue(zoom, 1) == -1.0f);
    VERIFY(Input::IsActionHeld(zoom, 1));

    // The key the file put on Interact, read through the player the file put the keyboard on. The binding asks
    // for ctrl, so the key alone does not answer for it
    RunFrame(server, KeyEvent(Input::InputEvent::KeyDown, Input::Key::Q));
    VERIFY(!Input::IsActionHeld(interact, 1));

    RunFrame(server, KeyEvent(Input::InputEvent::KeyDown, Input::Key::LeftControl));
    VERIFY(Input::IsActionHeld(interact, 1));

    // The same key on player 0 does not answer, because player 0 is on a pad now
    VERIFY(!Input::IsActionHeld(interact, 0));
    VERIFY(Input::GetLastActionPlayer(interact) == 1);

    // A player can hold both devices, which is the usual case for a single character. Put the keyboard on
    // player 0 as well and the same key answers for it again
    VERIFY(map->AddPlayerDevice(0, Input::KeyboardMouseDevice, 0));
    VERIFY(map->PlayerHasDevice(0, Input::GamePadDevice));
    VERIFY(map->PlayerHasDevice(0, Input::KeyboardMouseDevice));

    RunFrame(server, NoEvent());
    VERIFY(Input::IsActionHeld(interact, 0));
    VERIFY(Input::IsActionHeld(interact, 1));

    // A slot holds at most MaxDevicesPerPlayer devices
    VERIFY(!map->AddPlayerDevice(0, Input::GamePadDevice, 1));

    // Save writes the player file, and what it writes is the map as it is now, so reading it back gives the
    // same thing
    VERIFY(map->Save());

    map->ClearBindings(interact);
    VERIFY(map->GetBindingCount(interact) == 0);

    VERIFY(map->Load());
    VERIFY(map->GetBindingCount(interact) == 1);
    VERIFY(map->GetBinding(interact, 0).code == (IndexT)Input::Key::Q);

    // Both devices on player 0 survive the write and the read
    VERIFY(map->PlayerHasDevice(0, Input::GamePadDevice));
    VERIFY(map->PlayerHasDevice(0, Input::KeyboardMouseDevice));

    // An id you keep is still the same action after a reload
    VERIFY(map->FindAction("Interact") == interact);

    // The definitions file is never written. With no player file the map is what the project defined, which is
    // the binding the definitions gave Interact rather than the one the player had
    map->SetUserPath("temp:actionmap-test-none.json");
    map->ClearBindings(interact);
    VERIFY(map->Load());
    VERIFY(map->GetBinding(interact, 0).code == (IndexT)Input::Key::E);

    // A rename keeps the id, because the id is the index the reads take. The name is what the lookup uses, so
    // the old name is gone and the new one points at the same action
    VERIFY(map->RenameAction(interact, "Grab"));
    VERIFY(map->FindAction("Grab") == interact);
    VERIFY(map->FindAction("Interact") == Input::InvalidAction);

    // The reads go through the id, so a rename does not change what the action answers for
    RunFrame(server, KeyEvent(Input::InputEvent::KeyDown, Input::Key::E));
    VERIFY(Input::IsActionHeld(interact, 0));

    // A name another action already has is not taken, and an empty name is not taken. The action keeps the
    // name it had
    VERIFY(!map->RenameAction(interact, "Forward"));
    VERIFY(!map->RenameAction(interact, Util::String()));
    VERIFY(map->FindAction("Grab") == interact);

    // The name the action already has is allowed, because that is the same action
    VERIFY(map->RenameAction(interact, "Grab"));

    // A removed action keeps its slot, because an id is the index the reads take and the actions after it must
    // not move. The name is out of the lookup and the action answers for nothing
    VERIFY(map->RemoveAction(interact));
    VERIFY(map->IsRemoved(interact));
    VERIFY(map->FindAction("Grab") == Input::InvalidAction);
    VERIFY(!Input::IsActionHeld(interact, 0));
    VERIFY(Input::GetLastActionPlayer(interact) == InvalidIndex);

    // A new action takes a new slot at the end rather than the one the removed action left, and the ids that
    // were there before stay where they are
    const Input::ActionId grab = map->Register("Grab", Input::DigitalAction);
    VERIFY(grab != Input::InvalidAction);
    VERIFY(grab != interact);
    VERIFY(map->FindAction("Grab") == grab);
    VERIFY(map->FindAction("Forward") == forward);

    // An action that is not in use is not removed, and one that is already removed is not removed again
    VERIFY(!map->RemoveAction(Input::InvalidAction));
    VERIFY(!map->RemoveAction(interact));

    // A removed action is not written, so the file holds the actions that are still there. Reload does not
    // give the slot back, so the name the definitions file still has becomes a new action at the end
    VERIFY(map->Save());
    VERIFY(map->Load());
    VERIFY(map->IsRemoved(interact));
    VERIFY(map->FindAction("Grab") == grab);
    VERIFY(map->FindAction("Interact") != interact);

    RemoveFile(defaultPath);
    RemoveFile(userPath);
    RemoveFile("temp:actionmap-test-none.json");

    server->Close();
    server = nullptr;
}

} // namespace Test
//------------------------------------------------------------------------------
