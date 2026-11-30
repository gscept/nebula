//------------------------------------------------------------------------------
//  @file glfwgamepad.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "input/glfw/glfwgamepad.h"
#include "io/console.h"
#include "GLFW/glfw3.h"

namespace GLFW
{
__ImplementClass(GLFW::GLFWGamePad, 'GPGP', Base::GamePadBase);

using namespace Input;

//------------------------------------------------------------------------------
/**
    A GLFW button index as the code this class answers with. The two orders are different, so this is
    the mapping rather than an assumption that they are the same.
*/
static const IndexT glfwButtonToCode[GLFW_GAMEPAD_BUTTON_LAST + 1] =
{
    Base::GamePadBase::AButton,             // GLFW_GAMEPAD_BUTTON_A
    Base::GamePadBase::BButton,             // GLFW_GAMEPAD_BUTTON_B
    Base::GamePadBase::XButton,             // GLFW_GAMEPAD_BUTTON_X
    Base::GamePadBase::YButton,             // GLFW_GAMEPAD_BUTTON_Y
    Base::GamePadBase::LeftShoulderButton,  // GLFW_GAMEPAD_BUTTON_LEFT_BUMPER
    Base::GamePadBase::RightShoulderButton, // GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER
    Base::GamePadBase::BackButton,          // GLFW_GAMEPAD_BUTTON_BACK
    Base::GamePadBase::StartButton,         // GLFW_GAMEPAD_BUTTON_START
    Base::GamePadBase::HomeButton,          // GLFW_GAMEPAD_BUTTON_GUIDE
    Base::GamePadBase::LeftThumbButton,     // GLFW_GAMEPAD_BUTTON_LEFT_THUMB
    Base::GamePadBase::RightThumbButton,    // GLFW_GAMEPAD_BUTTON_RIGHT_THUMB
    Base::GamePadBase::DPadUpButton,        // GLFW_GAMEPAD_BUTTON_DPAD_UP
    Base::GamePadBase::DPadRightButton,     // GLFW_GAMEPAD_BUTTON_DPAD_RIGHT
    Base::GamePadBase::DPadDownButton,      // GLFW_GAMEPAD_BUTTON_DPAD_DOWN
    Base::GamePadBase::DPadLeftButton,      // GLFW_GAMEPAD_BUTTON_DPAD_LEFT
};

//------------------------------------------------------------------------------
/**
    A GLFW axis index as the code this class answers with.
*/
static const IndexT glfwAxisToCode[GLFW_GAMEPAD_AXIS_LAST + 1] =
{
    Base::GamePadBase::LeftThumbXAxis,      // GLFW_GAMEPAD_AXIS_LEFT_X
    Base::GamePadBase::LeftThumbYAxis,      // GLFW_GAMEPAD_AXIS_LEFT_Y
    Base::GamePadBase::RightThumbXAxis,     // GLFW_GAMEPAD_AXIS_RIGHT_X
    Base::GamePadBase::RightThumbYAxis,     // GLFW_GAMEPAD_AXIS_RIGHT_Y
    Base::GamePadBase::LeftTriggerAxis,     // GLFW_GAMEPAD_AXIS_LEFT_TRIGGER
    Base::GamePadBase::RightTriggerAxis,    // GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER
};

//------------------------------------------------------------------------------
/**
*/
GLFWGamePad::GLFWGamePad()
{
    // empty
}

//------------------------------------------------------------------------------
/**
*/
GLFWGamePad::~GLFWGamePad()
{
    // empty
}

//------------------------------------------------------------------------------
/**
    Read the pad as it stands after the event pump. GLFW only updates its joystick state during the pump, so
    a poll before it gives the frame that was read last time.

    An axis keeps the value GLFW reports, with its Y positive when the thumb points down. That is not a game
    convention. The scale on a binding is what turns it into one. A trigger is the one axis that is not kept
    as GLFW reports it, because it reports -1 at rest and 1 fully pressed, and Base::GamePadBase documents a
    trigger as 0 to 1.
*/
void
GLFWGamePad::Poll()
{
    this->frameEvents.Clear();

    if (this->index > (IndexT)GLFW_JOYSTICK_LAST)
    {
        this->isConnected = false;
        return;
    }

    GLFWgamepadstate state;
    if (!glfwGetGamepadState(GLFW_JOYSTICK_1 + this->index, &state))
    {
        if (glfwJoystickPresent(GLFW_JOYSTICK_1 + this->index))
        {
            const char* guid = glfwGetJoystickGUID(GLFW_JOYSTICK_1 + this->index);
            if (guid != nullptr && this->warnedGuid != Util::String(guid))
            {
                this->warnedGuid = guid;

                const char* name = glfwGetJoystickName(GLFW_JOYSTICK_1 + this->index);
                const Util::String msg = Util::String("Joystick ") + (name != nullptr ? Util::String(name) : Util::String("Unknown")) +
                    " has no gamepad mapping, guid " + Util::String(guid);

                if (IO::Console::HasInstance() && IO::Console::Instance()->IsOpen())
                    IO::Console::Instance()->Warning(msg);
                else
                    n_printf("%s\n", msg.AsCharPtr());
            }
        }

        this->isConnected = false;

        // A pad that is not there has no value, so put the axes back to 0 rather than leave them at what the
        // last poll had. A player who drops a pad should not keep moving with the thumb the pad last had on it
        this->axisValues.Fill(0.0f);
        return;
    }

    this->isConnected = true;

    for (IndexT i = 0; i <= GLFW_GAMEPAD_BUTTON_LAST; i++)
    {
        const IndexT code = glfwButtonToCode[i];
        ButtonState& buttonState = this->buttonStates[code];
        const bool pressed = state.buttons[i] == 1;

        if (pressed == buttonState.pressed)
            continue;

        InputEvent event;
        event.SetType(pressed ? InputEvent::GamePadButtonDown : InputEvent::GamePadButtonUp);
        event.SetDeviceIndex(this->index);
        event.SetGamePadButton(code);
        this->frameEvents.Append(event);

        buttonState.down = pressed;
        buttonState.up = !pressed;
        buttonState.pressed = pressed;
    }

    for (IndexT i = 0; i <= GLFW_GAMEPAD_AXIS_LAST; i++)
    {
        float value = state.axes[i];

        // A thumb reports -1 to 1 with 0 at the rest position. A trigger reports -1 at rest and 1 fully
        // pressed, so it is put on the 0 to 1 range Base::GamePadBase documents. Read the way GLFW reports
        // it, a trigger that is not touched answers as a full value in the negative direction
        if (i == GLFW_GAMEPAD_AXIS_LEFT_TRIGGER || i == GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER)
            value = (value + 1.0f) * 0.5f;

        this->axisValues[glfwAxisToCode[i]] = value;
    }
}

//------------------------------------------------------------------------------
/**
    The edges this frame's poll produced. The input server puts these into the handler chain, so a game pad
    button is visible to a handler that works on events rather than on a polled state.
*/
Util::Array<Input::InputEvent>
GLFWGamePad::GetStateAsInputEvents() const
{
    return this->frameEvents;
}

} // namespace GLFW
//------------------------------------------------------------------------------
