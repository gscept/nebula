#pragma once
//------------------------------------------------------------------------------
/**
    @class GLFW::GLFWGamePad

    One game pad, read through GLFW.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "input/base/gamepadbase.h"
#include "util/string.h"

namespace GLFW
{
class GLFWGamePad : public Base::GamePadBase
{
    __DeclareClass(GLFWGamePad);
public:
    /// constructor
    GLFWGamePad();
    /// destructor
    virtual ~GLFWGamePad();

    /// read the pad and put this frame's state on it
    virtual void Poll();

    /// the button edges the last poll produced
    virtual Util::Array<Input::InputEvent> GetStateAsInputEvents() const;

private:
    /// the edges recorded by the poll, kept so the events can be handed to the handler chain
    Util::Array<Input::InputEvent> frameEvents;

    /// the joystick this handler has already reported as unmapped, so the same one is not printed every frame
    Util::String warnedGuid;
};

} // namespace GLFW
//------------------------------------------------------------------------------
