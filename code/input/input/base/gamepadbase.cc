//------------------------------------------------------------------------------
//  gamepadbase.cc
//  (C) 2007 Radon Labs GmbH
//  (C) 2013-2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "input/base/gamepadbase.h"

namespace Base
{
__ImplementClass(Base::GamePadBase, 'IGPB', Input::InputHandler);

using namespace Input;
using namespace Util;

Util::Dictionary<Util::String, GamePadBase::Button> GamePadBase::buttonDict;
Util::Dictionary<Util::String, GamePadBase::Axis> GamePadBase::axisDict;

//------------------------------------------------------------------------------
/**
*/
GamePadBase::GamePadBase() :
    index(0),
    isConnected(false),
    buttonStates(NumButtons),
    axisValues(NumAxes, 0.0f),
    vibratorsDirty(false),
    hasTransform(false),
    lowFreqVibrator(0.0f),
    highFreqVibrator(0.0f),
    creatorThreadId(Threading::Thread::GetMyThreadId())
{
    // empty
}

//------------------------------------------------------------------------------
/**
*/
GamePadBase::~GamePadBase()
{
    // empty
}

//------------------------------------------------------------------------------
/**
*/
void
GamePadBase::OnAttach()
{
    InputHandler::OnAttach();

    // need to reset our state
    ButtonState initialButtonState;
    this->buttonStates.Fill(initialButtonState);
    this->axisValues.Fill(0.0f);
}

//------------------------------------------------------------------------------
/**
*/
void
GamePadBase::OnBeginFrame()
{
    InputHandler::OnBeginFrame();

    for (IndexT i = 0; i < this->buttonStates.Size(); i++)
    {
        this->buttonStates[i].down = false;
        this->buttonStates[i].up = false;
    }
}

//------------------------------------------------------------------------------
/**
*/
void
GamePadBase::OnReset()
{
    InputHandler::OnReset();

    // reset button states (should behave as if the player
    // suddenly released all buttons and triggers)
    IndexT i;
    for (i = 0; i < this->buttonStates.Size(); i++)
    {
        ButtonState& btnState = this->buttonStates[i];
        if (btnState.pressed)
        {
            btnState.up = true;
        }
        else
        {
            btnState.up = false;
        }
        btnState.down = false;
        btnState.pressed = false;
    }
    this->axisValues.Fill(0.0f);
}

//------------------------------------------------------------------------------
/**
*/
String
GamePadBase::ButtonAsString(Button btn)
{
    switch (btn)
    {
        case DPadUpButton:          return "DPadUpButton";
        case DPadDownButton:        return "DPadDownButton";
        case DPadLeftButton:        return "DPadLeftButton";
        case DPadRightButton:       return "DPadRightButton";
        case StartButton:           return "StartButton";
        case BackButton:            return "BackButton";
        case LeftThumbButton:       return "LeftThumbButton";
        case RightThumbButton:      return "RightThumbButton";
        case LeftShoulderButton:    return "LeftShoulderButton";        
        case RightShoulderButton:   return "RightShoulderButton";        
        case AButton:               return "AButton";
        case BButton:               return "BButton";
        case XButton:               return "XButton";
        case YButton:               return "YButton";
        case HomeButton:            return "HomeButton";
        case PlusButton:            return "PlusButton";
        case MinusButton:           return "MinusButton";
        case OneButton:             return "OneButton";
        case TwoButton:             return "TwoButton";
        case ZButton:               return "ZButton";
        case CButton:               return "CButton";
        case SelectButton:          return "SelectButton";
        default:
            n_error("GamePadBase::ButtonAsString(): invalid button code!\n");
            return "";
    }
}

//------------------------------------------------------------------------------
/**
*/
String
GamePadBase::AxisAsString(Axis axis)
{
    switch (axis)
    {
        case LeftTriggerAxis:   return "LeftTriggerAxis";
        case RightTriggerAxis:  return "RightTriggerAxis";
        case LeftThumbXAxis:    return "LeftThumbXAxis";
        case LeftThumbYAxis:    return "LeftThumbYAxis";
        case RightThumbXAxis:   return "RightThumbXAxis";
        case RightThumbYAxis:   return "RightThumbYAxis";
        default:
            n_error("GamePadBase::AxisAsString(): invalid axis code!\n");
            return "";
    }
}

//------------------------------------------------------------------------------
/**
*/
GamePadBase::Button
GamePadBase::ButtonFromString(const Util::String& str)
{
    if (buttonDict.IsEmpty())
    {
        SetupDicts();
    }
    if (!buttonDict.Contains(str))
        return InvalidButton;
    return buttonDict[str];
}

//------------------------------------------------------------------------------
/**
*/
GamePadBase::Axis
GamePadBase::AxisFromString(const Util::String& str)
{
    if (axisDict.IsEmpty())
    {
        SetupDicts();
    }
    if (!axisDict.Contains(str))
        return InvalidAxis;
    return axisDict[str];
}

//------------------------------------------------------------------------------
/**
*/
void
GamePadBase::SetupDicts()
{
    buttonDict.Add("DPadUpButton", DPadUpButton);
    buttonDict.Add("DPadDownButton", DPadDownButton);
    buttonDict.Add("DPadLeftButton", DPadLeftButton);
    buttonDict.Add("DPadRightButton", DPadRightButton);
    buttonDict.Add("StartButton", StartButton);
    buttonDict.Add("BackButton", BackButton);
    buttonDict.Add("LeftThumbButton", LeftThumbButton);
    buttonDict.Add("RightThumbButton", RightThumbButton);
    buttonDict.Add("LeftShoulderButton", LeftShoulderButton);
    buttonDict.Add("RightShoulderButton", RightShoulderButton);
    buttonDict.Add("AButton", AButton);
    buttonDict.Add("BButton", BButton);
    buttonDict.Add("XButton", XButton);
    buttonDict.Add("YButton", YButton);
    buttonDict.Add("HomeButton", HomeButton);
    buttonDict.Add("PlusButton", PlusButton);
    buttonDict.Add("MinusButton", MinusButton);
    buttonDict.Add("OneButton", OneButton);
    buttonDict.Add("TwoButton", TwoButton);
    buttonDict.Add("ZButton", ZButton);
    buttonDict.Add("CButton", CButton);
    buttonDict.Add("SelectButton", SelectButton);

    axisDict.Add("LeftTriggerAxis", LeftTriggerAxis);
    axisDict.Add("RightTriggerAxis", RightTriggerAxis);
    axisDict.Add("LeftThumbXAxis", LeftThumbXAxis);
    axisDict.Add("LeftThumbYAxis", LeftThumbYAxis);
    axisDict.Add("RightThumbXAxis", RightThumbXAxis);
    axisDict.Add("RightThumbYAxis", RightThumbYAxis);
}

//------------------------------------------------------------------------------
/**
    This method should return the current state of the game pad
    as input events. It is up to a specific subclass to implement
    this method.
*/
Array<InputEvent>
GamePadBase::GetStateAsInputEvents() const
{
    Array<InputEvent> emptyArray;
    return emptyArray;
}

} // namespace Base
