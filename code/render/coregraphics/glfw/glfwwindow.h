#pragma once
//------------------------------------------------------------------------------
/**
    Implements a window using GLFW
    
    @copyright
    (C) 2016-2020 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "GLFW/glfw3.h"
#include "util/fixedarray.h"
#include "coregraphics/window.h"
#include "coregraphics/displaymode.h"
#include "coregraphics/swapchain.h"
#include "ids/idallocator.h"

namespace CoreGraphics
{

struct ResizeInfo
{
    uint newWidth : 16, newHeight : 16;
    bool done : 1;
    bool vsync : 1;
};

enum
{
    GLFW_Window,
    GLFW_DisplayMode,
    GLFW_SwapFrame,
    GLFW_SetupInfo,
    GLFW_ResizeInfo,
    GLFW_Swapchain,
    GLFW_UserData,
    GLFW_WindowedPosition       // where the window was before it went fullscreen
};

typedef Ids::IdAllocator<
      GLFWwindow*                   
    , CoreGraphics::DisplayMode     
    , IndexT                        
    , WindowCreateInfo
    , ResizeInfo
    , SwapchainId
    , void*
    , Math::int2
> GLFWWindowAllocatorType;
extern GLFWWindowAllocatorType glfwWindowAllocator;
} // namespace CoreGraphics

namespace GLFW
{

/// Keyboard callback
void KeyFunc(const CoreGraphics::WindowId& id, int key, int scancode, int action, int mods);
/// Character callback
void CharFunc(const CoreGraphics::WindowId& id, unsigned int key);
/// File drop callback
void DropFunc(const CoreGraphics::WindowId& id, int path_count, const char* paths[]);
/// Mouse Button callback
void MouseButtonFunc(const CoreGraphics::WindowId& id, int button, int action, int mods);
/// Mouse callback
void MouseFunc(const CoreGraphics::WindowId& id, double xpos, double ypos);
/// Scroll callback
void ScrollFunc(const CoreGraphics::WindowId& id, double xs, double ys);
/// window close func
void CloseFunc(const CoreGraphics::WindowId& id);
/// window focus
void FocusFunc(const CoreGraphics::WindowId& id, int focus);
/// tell a focus loss that happened while polling, unless another window of the app took the focus
void FlushFocusLoss();
/// window resize
void ResizeFunc(const CoreGraphics::WindowId& id, int width, int height);
/// Window move
void MoveFunc(const CoreGraphics::WindowId& id, int x, int y);

/// declare static key function as friend
void staticKeyFunc(GLFWwindow *window, int key, int scancode, int action, int mods);
/// declare static mouse button function as friend
void staticMouseButtonFunc(GLFWwindow *window, int button, int action, int mods);
/// declare static mouse function as friend
void staticMouseFunc(GLFWwindow *window, double xpos, double ypos);
/// declare static scroll function as friend
void staticScrollFunc(GLFWwindow *window, double xs, double ys);
/// declare static close function as friend
void staticCloseFunc(GLFWwindow * window);
/// declare static focus function as friend
void staticFocusFunc(GLFWwindow * window, int focus);
/// declare static size function as friend
void staticSizeFunc(GLFWwindow* window, int width, int height);
/// declare static char function as friend
void staticCharFunc(GLFWwindow* window, unsigned int key);

/// how many pixels window positions, and sizes of ImGui windows, have per unit of GLFW's
Math::vec2 PixelsPerUnit();
/// whether the window system lets windows be placed and tells where they are
bool HasWindowPositions();

/// enables callbacks
void EnableCallbacks(const CoreGraphics::WindowId& id);
/// disables callbacks
void DisableCallbacks(const CoreGraphics::WindowId& id);

/// internal setup function, either does embedding or ordinary opening
const CoreGraphics::WindowId InternalSetupFunction(const CoreGraphics::WindowCreateInfo& info);

}
