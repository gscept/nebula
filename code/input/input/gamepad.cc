//------------------------------------------------------------------------------
//  gamepad.cc
//  (C) 2007 Radon Labs GmbH
//  (C) 2013-2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "input/gamepad.h"
#if __WIN32__ || __LINUX__
namespace Input
{
__ImplementClass(Input::GamePad, 'GMPD', GLFW::GLFWGamePad);
}

#else
#error "GamePad class not implemented on this platform!"
#endif
