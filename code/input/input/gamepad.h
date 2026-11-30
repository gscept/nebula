#pragma once
//------------------------------------------------------------------------------
/**
    @class Input::GamePad

    An input handler which represents a game pad.

    GLFW is the game pad on Windows and Linux. It reports a fixed set of buttons and axes, and those are the
    codes Base::GamePadBase uses.

    Keep this branch before __VULKAN__. A Linux build with the Vulkan renderer defines both, and a build that
    takes the __VULKAN__ branch lands on Base::GamePadBase, which has no device to read.

    @copyright
    (C) 2007 Radon Labs GmbH
    (C) 2013-2020 Individual contributors, see AUTHORS file
*/
#if __WIN32__ || __LINUX__
#include "input/glfw/glfwgamepad.h"
namespace Input
{
    class GamePad : public GLFW::GLFWGamePad
    {
        __DeclareClass(GamePad);
    };
}
#else
#error "GamePad class not implemented on this platform!"
#endif
//------------------------------------------------------------------------------

