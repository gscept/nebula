//------------------------------------------------------------------------------
// glfwwindow.cc
// (C) 2016-2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------

#include "coregraphics/config.h"
#include "glfwwindow.h"
#include "glfwdisplaydevice.h"
#include "input/key.h"
#include "input/modifier.h"
#include "coregraphics/displayevent.h"
#include "coregraphics/displaydevice.h"
#include "math/scalar.h"
#include "coregraphics/swapchain.h"
#include "coregraphics/load/glimltypes.h"

#include "stb_image.h"
#include "io/ioserver.h"
#include "io/stream.h"
#include "io/uri.h"


#if __VULKAN__
#include "coregraphics/vk/vkgraphicsdevice.h"
#include "coregraphics/vk/vktypes.h"
#endif

namespace CoreGraphics
{

WindowId UpdatingWindow = CoreGraphics::InvalidWindowId;
WindowId FocusWindow = CoreGraphics::InvalidWindowId;
WindowId MainWindow = CoreGraphics::InvalidWindowId;
GLFWWindowAllocatorType glfwWindowAllocator(0x00FFFFFF);

}

using namespace CoreGraphics;
using namespace Math;
namespace GLFW
{

/// whether one of the app's windows has the focus, as last told to the event handlers
static bool AppFocused = false;
/// the window that lost the focus during this poll, if no other window of the app gained it yet
static CoreGraphics::WindowId PendingFocusLoss = CoreGraphics::InvalidWindowId;

//------------------------------------------------------------------------------
/**
*/
    /*
void
GLFWWindow::Reopen()
{
    // just ignore full screen if this window is embedded
    if (!this->embedded)
    {
        // if we toggle full screen, select monitor (just selects primary for the moment) and apply full screen
        if (this->fullscreen)
        {
            this->ApplyFullscreen();
        }
        else
        {
            // if not, set the window state and detach from the monitor
            glfwSetWindowMonitor(this->window, NULL, this->displayMode.GetXPos(), this->displayMode.GetYPos(), this->displayMode.GetWidth(), this->displayMode.GetHeight(), this->displayMode.GetRefreshRate());
        }
    }

    // only move window if not fullscreen
    if (!this->fullscreen)
    {
        // update window with new size and position
        glfwSetWindowPos(this->window, this->displayMode.GetXPos(), this->displayMode.GetYPos());
        glfwSetWindowSize(this->window, this->displayMode.GetWidth(), this->displayMode.GetHeight());
    }

    // post event
    GLFWDisplayDevice::Instance()->NotifyEventHandlers(DisplayEvent(DisplayEvent::WindowReopen, this->windowId));

    // open window again
    WindowBase::Reopen();
}
*/

//------------------------------------------------------------------------------
/**
*/
Input::Modifier::Code
ModsFromGlfw(int flags, Input::Key::Code key)
{
    Input::Modifier::Code mods = Input::Modifier::NoModifier;
    if (flags & GLFW_MOD_CONTROL)
        mods |= Input::Modifier::ControlModifier;
    if (flags & GLFW_MOD_SHIFT)
        mods |= Input::Modifier::ShiftModifier;
    if (flags & GLFW_MOD_ALT)
        mods |= Input::Modifier::AltModifier;
    if (flags & GLFW_MOD_SUPER)
        mods |= Input::Modifier::SuperModifier;

    if (Input::Modifier::IsModifier(key))
        mods |= Input::Modifier::FromKey(key);

    return mods;
}

//------------------------------------------------------------------------------
/**
*/
void
KeyFunc(const CoreGraphics::WindowId& id, int key, int scancode, int action, int mods)
{
    Input::Key::Code keyCode = GLFWDisplayDevice::TranslateKeyCode(key);
    DisplayEvent::Code evtype;
    switch (action)
    {
    case GLFW_REPEAT:
    case GLFW_PRESS:
        evtype = DisplayEvent::KeyDown;
        break;
    case GLFW_RELEASE:
        evtype = DisplayEvent::KeyUp;
        break;
    default:
        return;
    }
    if (Input::Key::InvalidKey != keyCode)
    {
        GLFWDisplayDevice::Instance()->NotifyEventHandlers(DisplayEvent(evtype, keyCode, ModsFromGlfw(mods, keyCode)));
    }
}

//------------------------------------------------------------------------------
/**
*/
void
CharFunc(const CoreGraphics::WindowId& id, unsigned int key)
{
    GLFWDisplayDevice::Instance()->NotifyEventHandlers(DisplayEvent(DisplayEvent::Character, (Input::Char)key));
}

//------------------------------------------------------------------------------
/**
*/
void
DropFunc(const CoreGraphics::WindowId& id, int path_count, const char* paths[])
{
    Util::Array<Util::String> files(path_count, 0);
    for (int i = 0; i < path_count; i++)
    {
        files.Append(Util::String(paths[i]));
    }
    GLFWDisplayDevice::Instance()->NotifyEventHandlers(DisplayEvent(DisplayEvent::Drop, files));
}

//------------------------------------------------------------------------------
/**
    A cursor position from GLFW in the window's display mode, which the swapchain and everything
    laid out in it (the UI, picking) use. GLFW gives the cursor in window coordinates. Under X11
    those are the display mode's. On Wayland they are logical units, while the display mode is the
    window's size times the monitor's content scale (2 on a desktop scaled 1.5, which is neither
    the logical size nor the framebuffer's), and after a resize it is the window's size again
*/
static vec2
CursorToPixels(GLFWwindow* wnd, const CoreGraphics::DisplayMode& mode, double x, double y)
{
    int windowWidth, windowHeight;
    glfwGetWindowSize(wnd, &windowWidth, &windowHeight);
    if (windowWidth > 0 && windowHeight > 0 && mode.GetWidth() > 0 && mode.GetHeight() > 0)
    {
        x *= (double)mode.GetWidth() / (double)windowWidth;
        y *= (double)mode.GetHeight() / (double)windowHeight;
    }
    return vec2((float)x, (float)y);
}

//------------------------------------------------------------------------------
/**
*/
void
MouseButtonFunc(const CoreGraphics::WindowId& id, int button, int action, int mods)
{
    DisplayEvent::Code act = action == GLFW_PRESS ? DisplayEvent::MouseButtonDown : DisplayEvent::MouseButtonUp;
    Input::MouseButton::Code but;
    switch (button)
    {
        case GLFW_MOUSE_BUTTON_LEFT:
            but = Input::MouseButton::LeftButton;
            break;
        case GLFW_MOUSE_BUTTON_RIGHT:
            but = Input::MouseButton::RightButton;
            break;
        case GLFW_MOUSE_BUTTON_MIDDLE:
            but = Input::MouseButton::MiddleButton;
            break;
        default:
            return;
    }

    GLFWwindow* wnd = glfwWindowAllocator.Get<GLFW_Window>(id.id);
    const CoreGraphics::DisplayMode& mode = glfwWindowAllocator.Get<GLFW_DisplayMode>(id.id);
    double x, y;
    glfwGetCursorPos(wnd, &x, &y);
    const vec2 absMousePos = CursorToPixels(wnd, mode, x, y);

    vec2 pos;
    pos.set(absMousePos.x / float(mode.GetWidth()), absMousePos.y / float(mode.GetHeight()));
    GLFWDisplayDevice::Instance()->NotifyEventHandlers(DisplayEvent(act, but, absMousePos, pos, ModsFromGlfw(mods, Input::Key::InvalidKey)));
}

//------------------------------------------------------------------------------
/**
*/
void
MouseFunc(const CoreGraphics::WindowId& id, double xpos, double ypos)
{
    GLFWwindow* wnd = glfwWindowAllocator.Get<GLFW_Window>(id.id);
    const CoreGraphics::DisplayMode& mode = glfwWindowAllocator.Get<GLFW_DisplayMode>(id.id);
    const vec2 absMousePos = CursorToPixels(wnd, mode, xpos, ypos);
    vec2 pos;
    pos.set(absMousePos.x / float(mode.GetWidth()), absMousePos.y / float(mode.GetHeight()));
    GLFWDisplayDevice::Instance()->NotifyEventHandlers(DisplayEvent(DisplayEvent::MouseMove, id, absMousePos, pos));
}

//------------------------------------------------------------------------------
/**
*/
void
ScrollFunc(const CoreGraphics::WindowId& id, double xs, double ys)
{
    if (ys != 0.0)
    {
        GLFWwindow* wnd = glfwWindowAllocator.Get<GLFW_Window>(id.id);

        double x, y;
        glfwGetCursorPos(wnd, &x, &y);

        const CoreGraphics::DisplayMode& mode = glfwWindowAllocator.Get<GLFW_DisplayMode>(id.id);
        const vec2 absMousePos = CursorToPixels(wnd, mode, x, y);
        vec2 pos;
        pos.set(absMousePos.x / float(mode.GetWidth()), absMousePos.y / float(mode.GetHeight()));
        GLFWDisplayDevice::Instance()->NotifyEventHandlers(DisplayEvent(ys > 0.0f ? DisplayEvent::MouseWheelForward : DisplayEvent::MouseWheelBackward, id, absMousePos, pos));
    }
}

//------------------------------------------------------------------------------
/**
*/
void
CloseFunc(const CoreGraphics::WindowId& id)
{
    GLFWDisplayDevice::Instance()->NotifyEventHandlers(DisplayEvent(DisplayEvent::CloseRequested, id));
}

//------------------------------------------------------------------------------
/**
*/
void
FocusFunc(const CoreGraphics::WindowId& id, int focus)
{
    if (focus)
    {
        CoreGraphics::FocusWindow = id;

        // Focus moving from one of the app's windows to another is not the app losing focus. The
        // window that lost it reported that first, and it is taken back here
        if (PendingFocusLoss != CoreGraphics::InvalidWindowId)
        {
            PendingFocusLoss = CoreGraphics::InvalidWindowId;
            return;
        }

        if (!AppFocused)
        {
            AppFocused = true;
            GLFWDisplayDevice::Instance()->NotifyEventHandlers(DisplayEvent(DisplayEvent::SetFocus, id));
        }
    }
    else
    {
        // Whether the app lost focus is only known once it is clear no other window of it gained
        // it, so it is told after the events are polled
        PendingFocusLoss = id;
    }
}

//------------------------------------------------------------------------------
/**
    Tell the focus loss that no other window of the app took back while polling.
*/
void
FlushFocusLoss()
{
    if (PendingFocusLoss == CoreGraphics::InvalidWindowId)
    {
        return;
    }

    const CoreGraphics::WindowId id = PendingFocusLoss;
    PendingFocusLoss = CoreGraphics::InvalidWindowId;
    AppFocused = false;
    GLFWDisplayDevice::Instance()->NotifyEventHandlers(DisplayEvent(DisplayEvent::KillFocus, id));
}

//------------------------------------------------------------------------------
/**
*/
void
EnableCallbacks(const CoreGraphics::WindowId & id)
{
    GLFWwindow* window = glfwWindowAllocator.Get<GLFW_Window>(id.id);
    glfwSetKeyCallback(window, [](GLFWwindow * window, int key, int scancode, int action, int mods)
    {
        CoreGraphics::WindowId id = reinterpret_cast<uintptr_t>(glfwGetWindowUserPointer(window));
        KeyFunc(id, key, scancode, action, mods);
    });
    glfwSetMouseButtonCallback(window, [](GLFWwindow * window, int button, int action, int mods)
    {
        CoreGraphics::WindowId id = reinterpret_cast<uintptr_t>(glfwGetWindowUserPointer(window));
        MouseButtonFunc(id, button, action, mods);
    });
    glfwSetCursorPosCallback(window, [](GLFWwindow * window, double xpos, double ypos)
    {
        CoreGraphics::WindowId id = reinterpret_cast<uintptr_t>(glfwGetWindowUserPointer(window));
        MouseFunc(id, xpos, ypos);
    });
    glfwSetWindowCloseCallback(window, [](GLFWwindow * window)
    {
        CoreGraphics::WindowId id = reinterpret_cast<uintptr_t>(glfwGetWindowUserPointer(window));
        CloseFunc(id);
    });
    glfwSetWindowFocusCallback(window, [](GLFWwindow * window, int focus)
    {
        CoreGraphics::WindowId id = reinterpret_cast<uintptr_t>(glfwGetWindowUserPointer(window));
        FocusFunc(id, focus);
    });
    glfwSetWindowSizeCallback(window, [](GLFWwindow * window, int width, int height)
    {
        CoreGraphics::WindowId id = reinterpret_cast<uintptr_t>(glfwGetWindowUserPointer(window));
        ResizeFunc(id, width, height);
    });
    glfwSetWindowPosCallback(window, [](GLFWwindow* window, int x, int y)
    {
        CoreGraphics::WindowId id = reinterpret_cast<uintptr_t>(glfwGetWindowUserPointer(window));
        MoveFunc(id, x, y);
    });
    glfwSetScrollCallback(window, [](GLFWwindow * window, double xs, double ys)
    {
        CoreGraphics::WindowId id = reinterpret_cast<uintptr_t>(glfwGetWindowUserPointer(window));
        ScrollFunc(id, xs, ys);
    });
    glfwSetCharCallback(window, [](GLFWwindow * window, unsigned int key)
    {
        CoreGraphics::WindowId id = reinterpret_cast<uintptr_t>(glfwGetWindowUserPointer(window));
        CharFunc(id, key);
    });
    glfwSetDropCallback(window, [](GLFWwindow* window, int path_count, const char* paths[])
    {
        CoreGraphics::WindowId id = reinterpret_cast<uintptr_t>(glfwGetWindowUserPointer(window));
        DropFunc(id, path_count, paths);
    });
    glfwSetCursorEnterCallback(window, [](GLFWwindow* window, int entered)
    {
        int foo = 5;
    });
}

//------------------------------------------------------------------------------
/**
*/
void
DisableCallbacks(const CoreGraphics::WindowId & id)
{
    GLFWwindow* window = glfwWindowAllocator.Get<GLFW_Window>(id.id);
    glfwSetKeyCallback(window, nullptr);
    glfwSetMouseButtonCallback(window, nullptr);
    glfwSetCursorPosCallback(window, nullptr);
    glfwSetWindowCloseCallback(window, nullptr);
    glfwSetWindowFocusCallback(window, nullptr);
    glfwSetWindowSizeCallback(window, nullptr);
    glfwSetScrollCallback(window, nullptr);
    glfwSetCharCallback(window, nullptr);
    glfwSetDropCallback(window, nullptr);
}

//------------------------------------------------------------------------------
/**
    How many pixels a unit of an ImGui window's size is. ImGui lays its windows out in the main
    window's pixels, while Wayland sizes a window in logical units and scales its image to fit them.
    With the main window's ratio the UI has the same size in both. Everywhere else a unit is a pixel
*/
vec2
PixelsPerUnit()
{
    if (glfwGetPlatform() != GLFW_PLATFORM_WAYLAND || CoreGraphics::MainWindow == CoreGraphics::InvalidWindowId)
    {
        return vec2(1.0f, 1.0f);
    }

    int width, height;
    glfwGetWindowSize(glfwWindowAllocator.Get<GLFW_Window>(CoreGraphics::MainWindow.id), &width, &height);
    n_assert(width > 0 && height > 0);

    // A resize the display mode doesn't have yet is already in the window's size
    const ResizeInfo& resize = glfwWindowAllocator.Get<GLFW_ResizeInfo>(CoreGraphics::MainWindow.id);
    const CoreGraphics::DisplayMode& mode = glfwWindowAllocator.Get<GLFW_DisplayMode>(CoreGraphics::MainWindow.id);
    const float pixelWidth = resize.done ? (float)mode.GetWidth() : (float)resize.newWidth;
    const float pixelHeight = resize.done ? (float)mode.GetHeight() : (float)resize.newHeight;
    return vec2(pixelWidth / (float)width, pixelHeight / (float)height);
}

//------------------------------------------------------------------------------
/**
    The size to ask GLFW for, for an ImGui window of a size in pixels
*/
static int2
PixelsToUnits(int width, int height)
{
    const vec2 scale = PixelsPerUnit();
    return int2{ Math::max(1, (int)(width / scale.x + 0.5f)), Math::max(1, (int)(height / scale.y + 0.5f)) };
}

//------------------------------------------------------------------------------
/**
    The position to ask GLFW for, for a position in pixels. It can be negative, left of or above the
    first monitor
*/
static int2
PositionToUnits(int x, int y)
{
    const vec2 scale = PixelsPerUnit();
    return int2{ (int)Math::floor(x / scale.x + 0.5f), (int)Math::floor(y / scale.y + 0.5f) };
}

//------------------------------------------------------------------------------
/**
    The position in pixels of a position from GLFW
*/
static int2
PositionToPixels(int x, int y)
{
    const vec2 scale = PixelsPerUnit();
    return int2{ (int)Math::floor(x * scale.x + 0.5f), (int)Math::floor(y * scale.y + 0.5f) };
}

//------------------------------------------------------------------------------
/**
    Whether windows can be placed, and tell where they are. On Wayland that takes a compositor with
    the xx-zones protocol, and GLFW only tells by the error it gives without it
*/
bool
HasWindowPositions()
{
    if (glfwGetPlatform() != GLFW_PLATFORM_WAYLAND)
    {
        return true;
    }
    if (CoreGraphics::MainWindow == CoreGraphics::InvalidWindowId)
    {
        return false;
    }

    static const bool hasPositions = []()
    {
        int x, y;
        glfwGetError(nullptr);
        glfwGetWindowPos(glfwWindowAllocator.Get<GLFW_Window>(CoreGraphics::MainWindow.id), &x, &y);
        return glfwGetError(nullptr) != GLFW_FEATURE_UNAVAILABLE;
    }();
    return hasPositions;
}

//------------------------------------------------------------------------------
/**
*/
const WindowId
InternalSetupFunction(const WindowCreateInfo& info)
{
    glfwWindowHint(GLFW_RED_BITS, 8);
    glfwWindowHint(GLFW_GREEN_BITS, 8);
    glfwWindowHint(GLFW_BLUE_BITS, 8);
    glfwWindowHint(GLFW_SRGB_CAPABLE, GL_TRUE);
    glfwWindowHint(GLFW_SAMPLES, info.aa == AntiAliasQuality::Low ? 2:
                                 info.aa == AntiAliasQuality::Medium ? 4:
                                info.aa == AntiAliasQuality::High ? 8 : 0);


    Ids::Id32 windowId = glfwWindowAllocator.Alloc();
    WindowId id = windowId;
    glfwWindowAllocator.Set<GLFW_SetupInfo>(windowId, info);
    glfwWindowAllocator.Set<GLFW_ResizeInfo>(windowId, { .newWidth = 0, .newHeight = 0, .done = true, .vsync = info.vsync });
    glfwWindowAllocator.Set<GLFW_UserData>(windowId, info.userData);
    glfwWindowAllocator.Set<GLFW_WindowedPosition>(windowId, int2{ 0, 0 });

    GLFWmonitor* monitor = GLFWDisplayDevice::Instance()->GetMonitor(Adapter::Code::Primary);
    n_assert(monitor);
    
    // get original window, if this is the first window, then the parent window will simply be nullptr
    CoreGraphics::DisplayMode& mode = glfwWindowAllocator.Get<GLFW_DisplayMode>(id.id);
    mode = info.mode;

#if __VULKAN__
    // if Vulkan, context is created and managed by render device
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
#endif
    // scale window according to platform dpi
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
    float xScale, yScale;

    if (mode.GetContentScale() == 1.0f)
    {
        glfwGetMonitorContentScale(monitor, &xScale, &yScale);
        float contentScale = Math::max(xScale, yScale);
        mode.SetWidth(info.mode.GetWidth() * contentScale);
        mode.SetHeight(info.mode.GetHeight() * contentScale);
        mode.SetContentScale(contentScale);
    }

    glfwWindowHint(GLFW_RESIZABLE, info.resizable ? GL_TRUE : GL_FALSE);
    glfwWindowHint(GLFW_DECORATED, info.decorated ? GL_TRUE : GL_FALSE);
    glfwWindowHint(GLFW_FOCUS_ON_SHOW, GL_FALSE);
    glfwWindowHint(GLFW_FOCUSED, GL_FALSE);

    // A window another system owns (an ImGui viewport) is shown by that system once it has its
    // place and size. Shown at creation, the window manager puts it wherever it likes first, and it
    // visibly jumps to its place a frame later. The position is a hint so the window manager uses it
    // from the start, instead of placing the window itself
    const bool owned = info.userData != nullptr;
    const int2 ownedPos = PositionToUnits(info.mode.GetXPos(), info.mode.GetYPos());
    glfwWindowHint(GLFW_VISIBLE, owned ? GL_FALSE : GL_TRUE);
    glfwWindowHint(GLFW_POSITION_X, owned ? ownedPos.x : GLFW_ANY_POSITION);
    glfwWindowHint(GLFW_POSITION_Y, owned ? ownedPos.y : GLFW_ANY_POSITION);

    // create window
    int2 createSize = int2{ (int)info.mode.GetWidth(), (int)info.mode.GetHeight() };
    if (owned)
    {
        createSize = PixelsToUnits(createSize.x, createSize.y);
    }
    GLFWwindow* wnd = glfwCreateWindow(createSize.x, createSize.y, info.title.Value(), nullptr, nullptr);

    if (!info.fullscreen)
    {
        // -1 for a corner means the window goes in the middle of the monitor it was
        // measured against. The size the window got, with the monitor's scale applied,
        // is the size that has to fit. Both are taken from GLFW, in the units it places
        // windows in, which on Wayland are not the display mode's. An ImGui window always
        // has a place, and left of or above the first monitor it is negative
        int x = owned ? ownedPos.x : info.mode.GetXPos();
        int y = owned ? ownedPos.y : info.mode.GetYPos();
        if (!owned && (x < 0 || y < 0))
        {
            int areaX, areaY, areaWidth, areaHeight, width, height;
            glfwGetMonitorWorkarea(monitor, &areaX, &areaY, &areaWidth, &areaHeight);
            glfwGetWindowSize(wnd, &width, &height);
            x = areaX + Math::max(0, (areaWidth - width) / 2);
            y = areaY + Math::max(0, (areaHeight - height) / 2);
        }
        glfwSetWindowPos(wnd, x, y);
    }
    else                    WindowApplyFullscreen(id, Adapter::Primary, true);

    // set user pointer to this window
    glfwSetWindowUserPointer(wnd, (void*)(uintptr_t)id.id);
    glfwSetWindowTitle(wnd, info.title.Value());
    if (info.icon.IsValid())
    {
        int x, y, channels;
        stbi_uc* icon = stbi_load(info.icon.Value(), &x, &y, &channels, 4);
        GLFWimage img;
        img.height = y;
        img.width = x;
        img.pixels = icon;
        glfwSetWindowIcon(wnd, 1, &img);
        free(icon);
    }

    glfwSwapInterval(info.vsync ? CoreGraphics::GetNumBufferedFrames() : 0);

    CoreGraphics::SwapchainCreateInfo swapCreate;
    swapCreate.displayMode = mode;
    swapCreate.vsync = info.vsync;
    swapCreate.window = wnd;
    SwapchainId swapchain = CoreGraphics::CreateSwapchain(swapCreate);

    glfwWindowAllocator.Set<GLFW_SwapFrame>(windowId, 0);
    glfwWindowAllocator.Set<GLFW_Window>(windowId, wnd);
    glfwWindowAllocator.Set<GLFW_Swapchain>(windowId, swapchain);

    // notify window is opened
    GLFW::GLFWDisplayDevice::Instance()->NotifyEventHandlers(DisplayEvent(DisplayEvent::WindowOpen, id));

    // enable callbacks
    GLFW::EnableCallbacks(id);
    return id;
}

//------------------------------------------------------------------------------
/**
*/
void
ResizeFunc(const CoreGraphics::WindowId& id, int width, int height)
{
    ResizeInfo& info = glfwWindowAllocator.Get<GLFW_ResizeInfo>(id.id);

    // only resize if size is not 0
    if (width != 0 && height != 0)
    {
        if (glfwWindowAllocator.Get<GLFW_UserData>(id.id) != nullptr)
        {
            const vec2 scale = PixelsPerUnit();
            width = (int)(width * scale.x + 0.5f);
            height = (int)(height * scale.y + 0.5f);
        }
        info.newWidth = width;
        info.newHeight = height;
        info.done = false;
    }
}

//------------------------------------------------------------------------------
/**
*/
void
MoveFunc(const CoreGraphics::WindowId& id, int x, int y)
{
    const int2 pos = PositionToPixels(x, y);
    GLFWDisplayDevice::Instance()->NotifyEventHandlers(DisplayEvent(DisplayEvent::WindowMoved, id, Math::vec2((float)pos.x, (float)pos.y), Math::vec2(0, 0)));
}


} // namespace GLFW

namespace CoreGraphics
{

#ifdef __VULKAN__
using namespace Vulkan;
#endif


//------------------------------------------------------------------------------
/**
*/
const Util::Array<CoreGraphics::WindowId>&
WindowGetCreated()
{
    return TrackedWindows;
}

Util::Array<CoreGraphics::WindowId> TrackedWindows;

//------------------------------------------------------------------------------
/**
*/
const WindowId
CreateMainWindow(const WindowCreateInfo& info)
{
    n_assert(MainWindow == CoreGraphics::InvalidWindowId);
    MainWindow = GLFW::InternalSetupFunction(info);
    CoreGraphics::WindowTakeFocus(MainWindow);
    FocusWindow = MainWindow;

    TrackedWindows.Append(MainWindow);

    return MainWindow;
}

//------------------------------------------------------------------------------
/**
*/
const WindowId
CreateWindow(const WindowCreateInfo& info)
{
    WindowId ret = GLFW::InternalSetupFunction(info);

    TrackedWindows.Append(ret);

    return ret;
}

//------------------------------------------------------------------------------
/**
*/
void
DestroyWindow(const WindowId id)
{
    GLFWwindow* wnd = glfwWindowAllocator.Get<GLFW_Window>(id.id);
    GLFW::DisableCallbacks(id);
    glfwDestroyWindow(wnd);

    CoreGraphics::SwapchainId swapchain = glfwWindowAllocator.Get<GLFW_Swapchain>(id.id);
    CoreGraphics::DestroySwapchain(swapchain);

    // close event
    GLFW::GLFWDisplayDevice::Instance()->NotifyEventHandlers(DisplayEvent(DisplayEvent::WindowClose, id));

    TrackedWindows.EraseIndex(TrackedWindows.FindIndex(id));

    glfwWindowAllocator.Dealloc(id.id);
}

//------------------------------------------------------------------------------
/**
*/
void
WindowResize(const WindowId id, SizeT newWidth, SizeT newHeight)
{
    GLFWwindow* wnd = glfwWindowAllocator.Get<GLFW_Window>(id.id);
    if (glfwWindowAllocator.Get<GLFW_UserData>(id.id) == nullptr)
    {
        glfwSetWindowSize(wnd, newWidth, newHeight);
        return;
    }

    const Math::int2 size = GLFW::PixelsToUnits(newWidth, newHeight);
    glfwSetWindowSize(wnd, size.x, size.y);

    // Wayland doesn't report a size the app set itself, so the swapchain is told here. Otherwise it
    // keeps its old size and is stretched over the window
    if (glfwGetPlatform() == GLFW_PLATFORM_WAYLAND)
    {
        const CoreGraphics::DisplayMode& mode = glfwWindowAllocator.Get<GLFW_DisplayMode>(id.id);
        ResizeInfo& info = glfwWindowAllocator.Get<GLFW_ResizeInfo>(id.id);
        info.newWidth = Math::max(newWidth, 1);
        info.newHeight = Math::max(newHeight, 1);
        info.done = info.newWidth == mode.GetWidth() && info.newHeight == mode.GetHeight();
    }
}

//------------------------------------------------------------------------------
/**
*/
Math::int2
WindowGetSize(const WindowId id)
{
    GLFWwindow* wnd = glfwWindowAllocator.Get<GLFW_Window>(id.id);
    Math::int2 ret;
    if (glfwGetPlatform() == GLFW_PLATFORM_WAYLAND && glfwWindowAllocator.Get<GLFW_UserData>(id.id) != nullptr)
    {
        // An ImGui window's size is in pixels, see PixelsPerUnit
        const ResizeInfo& info = glfwWindowAllocator.Get<GLFW_ResizeInfo>(id.id);
        const CoreGraphics::DisplayMode& mode = glfwWindowAllocator.Get<GLFW_DisplayMode>(id.id);
        ret.x = info.done ? mode.GetWidth() : info.newWidth;
        ret.y = info.done ? mode.GetHeight() : info.newHeight;
        return ret;
    }
    glfwGetWindowSize(wnd, &ret.x, &ret.y);
    return ret;
}

//------------------------------------------------------------------------------
/**
    The position is in the main window's pixels, for any window, see PixelsPerUnit
*/
void
WindowReposition(const WindowId id, int x, int y)
{
    // Without positions an ImGui window has to stay where it was created, see WindowGetPosition
    if (!GLFW::HasWindowPositions())
    {
        return;
    }

    CoreGraphics::DisplayMode& mode = glfwWindowAllocator.Get<GLFW_DisplayMode>(id.id);
    mode.SetXPos(x);
    mode.SetYPos(y);

    const Math::int2 pos = GLFW::PositionToUnits(x, y);
    glfwSetWindowPos(glfwWindowAllocator.Get<GLFW_Window>(id.id), pos.x, pos.y);
}

//------------------------------------------------------------------------------
/**
    In the main window's pixels, for any window, like in WindowReposition
*/
Math::int2
WindowGetPosition(const WindowId id)
{
    const bool owned = glfwWindowAllocator.Get<GLFW_UserData>(id.id) != nullptr;
    const CoreGraphics::DisplayMode& mode = glfwWindowAllocator.Get<GLFW_DisplayMode>(id.id);
    const Math::int2 asked{ mode.GetXPos(), mode.GetYPos() };
    if (!GLFW::HasWindowPositions())
    {
        // Wayland then neither tells where a window is nor lets the app move it. An ImGui window counts
        // as being where it was created, at 0 ImGui would take it for a part of the main window
        return owned ? asked : Math::int2{ 0, 0 };
    }

    int x, y;
    glfwGetWindowPos(glfwWindowAllocator.Get<GLFW_Window>(id.id), &x, &y);

    // A unit can be several pixels, so a window can't be on every one of them. If it is as close as it
    // gets to where it was asked to be, it is there. Otherwise ImGui is told that the window moved
    const Math::int2 askedUnits = GLFW::PositionToUnits(asked.x, asked.y);
    if (owned && askedUnits.x == x && askedUnits.y == y)
    {
        return asked;
    }
    return GLFW::PositionToPixels(x, y);
}

//------------------------------------------------------------------------------
/**
*/
void
WindowSetTitle(const WindowId id, const Util::String& title)
{
    GLFWwindow* wnd = glfwWindowAllocator.Get<GLFW_Window>(id.id);
    glfwSetWindowTitle(wnd, title.AsCharPtr());
}

//------------------------------------------------------------------------------
/**
*/
void
WindowSetIcon(const WindowId id, const Util::String& icon)
{
    GLFWwindow* wnd = glfwWindowAllocator.Get<GLFW_Window>(id.id);
    int x, y, channels;
    stbi_uc* iconData = stbi_load(icon.c_str(), &x, &y, &channels, 4);
    GLFWimage img;
    img.height = y;
    img.width = x;
    img.pixels = iconData;
    glfwSetWindowIcon(wnd, 1, &img);
    free(iconData);
}

//------------------------------------------------------------------------------
/**
*/
void
WindowApplyFullscreen(const WindowId id, Adapter::Code monitor, bool b)
{
    GLFWwindow* wnd = glfwWindowAllocator.Get<GLFW_Window>(id.id);
    const CoreGraphics::DisplayMode& mode = glfwWindowAllocator.Get<GLFW_DisplayMode>(id.id);

    if (wnd && b)
    {
        GLFWmonitor* mon;
        if (monitor == Adapter::Primary)
        {
            mon = glfwGetPrimaryMonitor();
        }
        else
        {
            int count;
            GLFWmonitor** monitors = glfwGetMonitors(&count);
            n_assert(monitor < count);
            mon = monitors[monitor];
        }
        // Where to go back to. In GLFW's units, as the resize to fullscreen can change the pixels per unit
        if (glfwGetWindowMonitor(wnd) == nullptr && GLFW::HasWindowPositions())
        {
            Math::int2& windowedPos = glfwWindowAllocator.Get<GLFW_WindowedPosition>(id.id);
            glfwGetWindowPos(wnd, &windowedPos.x, &windowedPos.y);
        }
        const GLFWvidmode* mode = glfwGetVideoMode(mon);
        glfwSetWindowMonitor(wnd, mon, 0, 0, mode->width, mode->height, 60);
    }
    else if (glfwGetWindowMonitor(wnd) != nullptr)
    {
        // Only a window that is fullscreen has a place to go back to, any other one stays as it is
        const Math::int2& windowedPos = glfwWindowAllocator.Get<GLFW_WindowedPosition>(id.id);
        glfwSetWindowMonitor(wnd, NULL, windowedPos.x, windowedPos.y, mode.GetWidth(), mode.GetHeight(), mode.GetRefreshRate());
    }
}

//------------------------------------------------------------------------------
/**
*/
void
WindowSetCursorVisible(const WindowId id, bool b)
{
    GLFWwindow* wnd = glfwWindowAllocator.Get<GLFW_Window>(id.id);
    glfwSetInputMode(wnd, GLFW_CURSOR, b ? GLFW_CURSOR_NORMAL : GLFW_CURSOR_HIDDEN);
    
}

//------------------------------------------------------------------------------
/**
    GLFW copies the pixels, so the image is freed right away; the cursor it made lives until the next one
*/
bool
WindowSetCursorImage(const WindowId id, const Util::String& path, int hotX, int hotY)
{
    static Util::Dictionary<uint32_t, GLFWcursor*> cursors;
    GLFWwindow* wnd = glfwWindowAllocator.Get<GLFW_Window>(id.id);
    GLFWcursor* cursor = nullptr;
    if (path.IsValid())
    {
        Ptr<IO::Stream> stream = IO::CreateStream(path);
        stream->SetAccessMode(IO::Stream::ReadAccess);
        if (!stream->Open())
        {
            n_warning("WindowSetCursorImage: can't open '%s'\n", path.AsCharPtr());
            return false;
        }
        int width, height, channels;
        void* data = stream->Map();
        stbi_uc* pixels = stbi_load_from_memory((const stbi_uc*)data, (int)stream->GetSize(), &width, &height, &channels, 4);
        stream->Unmap();
        stream->Close();
        if (pixels == nullptr)
        {
            n_warning("WindowSetCursorImage: '%s' isn't an image stb reads\n", path.AsCharPtr());
            return false;
        }
        GLFWimage image;
        image.width = width;
        image.height = height;
        image.pixels = pixels;
        cursor = glfwCreateCursor(&image, hotX, hotY);
        stbi_image_free(pixels);
        if (cursor == nullptr)
        {
            return false;
        }
    }
    glfwSetCursor(wnd, cursor);
    IndexT previous = cursors.FindIndex(id.id);
    if (previous != InvalidIndex)
    {
        glfwDestroyCursor(cursors.ValueAtIndex(previous));
        cursors.EraseAtIndex(previous);
    }
    if (cursor != nullptr)
    {
        cursors.Add(id.id, cursor);
    }
    return true;
}

//------------------------------------------------------------------------------
/**
*/
void
WindowSetCursorLocked(const WindowId id, bool b)
{
    GLFWwindow* wnd = glfwWindowAllocator.Get<GLFW_Window>(id.id);
    glfwSetInputMode(wnd, GLFW_CURSOR, b ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
}

//------------------------------------------------------------------------------
/**
*/
void
WindowTakeFocus(const WindowId id)
{
    GLFWwindow* wnd = glfwWindowAllocator.Get<GLFW_Window>(id.id);
    glfwFocusWindow(wnd);
}

//------------------------------------------------------------------------------
/**
*/
void
WindowSetMousePassThrough(const WindowId id, bool passthrough)
{
    GLFWwindow* wnd = glfwWindowAllocator.Get<GLFW_Window>(id.id);
    glfwSetWindowAttrib(wnd, GLFW_MOUSE_PASSTHROUGH, passthrough);
}

//------------------------------------------------------------------------------
/**
*/
bool
WindowIsHovered(const WindowId id)
{
    GLFWwindow* wnd = glfwWindowAllocator.Get<GLFW_Window>(id.id);
    return glfwGetWindowAttrib(wnd, GLFW_HOVERED);
}

//------------------------------------------------------------------------------
/**
    A cursor event is relative to where its window was when the event happened. Added to where the
    window is now, it is off by however far the window moved since, which for a window ImGui moves
    under the cursor is every frame. The cursor and the window are both read here, at the same time.
    The cursor is in the window's display mode, like the window's size (see CursorToPixels).
    The position is in the same pixels, see WindowGetPosition
*/
Math::vec2
WindowGetScreenCursorPosition(const WindowId id)
{
    GLFWwindow* wnd = glfwWindowAllocator.Get<GLFW_Window>(id.id);
    double x, y;
    glfwGetCursorPos(wnd, &x, &y);
    const vec2 pixels = GLFW::CursorToPixels(wnd, glfwWindowAllocator.Get<GLFW_DisplayMode>(id.id), x, y);
    const Math::int2 pos = WindowGetPosition(id);
    return Math::vec2(pixels.x + (float)pos.x, pixels.y + (float)pos.y);
}

//------------------------------------------------------------------------------
/**
*/
void*
WindowGetUserData(const WindowId id)
{
    return glfwWindowAllocator.Get<GLFW_UserData>(id.id);
}

//------------------------------------------------------------------------------
/**
*/
void
WindowShow(const WindowId id)
{
    GLFWwindow* wnd = glfwWindowAllocator.Get<GLFW_Window>(id.id);
    glfwShowWindow(wnd);
}

//------------------------------------------------------------------------------
/**
*/
void
WindowPresent(const WindowId id, const IndexT frameIndex)
{
    IndexT& frame = glfwWindowAllocator.Get<GLFW_SwapFrame>(id.id);
    if (frame != frameIndex)
    {
        CoreGraphics::SwapchainId swapchain = glfwWindowAllocator.Get<GLFW_Swapchain>(id.id);
        CoreGraphics::SwapchainPresent(swapchain);
        frame = frameIndex;
    }
}

//------------------------------------------------------------------------------
/**
*/
void
WindowPollEvents()
{
    glfwPollEvents();
    GLFW::FlushFocusLoss();
}

//------------------------------------------------------------------------------
/**
*/
void
WindowNewFrame(const WindowId id)
{
    ResizeInfo& info = glfwWindowAllocator.Get<GLFW_ResizeInfo>(id.id);
    if (!info.done)
    {
        info.done = true;

        CoreGraphics::DisplayMode& mode = glfwWindowAllocator.Get<GLFW_DisplayMode>(id.id);
        mode.SetWidth(info.newWidth);
        mode.SetHeight(info.newHeight);
        mode.SetAspectRatio(info.newWidth / float(info.newHeight));

        // Make a new swap chain from the old one, then destroy the old one. The old one has to still
        // exist when it's passed as oldSwapchain, and the new one takes over its surface
        CoreGraphics::SwapchainId swapchain = glfwWindowAllocator.Get<GLFW_Swapchain>(id.id);

        //CoreGraphics::BeginWindowResize();

        N_MARKER_BEGIN(CreateSwapchain, Window)
        GLFWwindow* wnd = glfwWindowAllocator.Get<GLFW_Window>(id.id);
        CoreGraphics::SwapchainCreateInfo newSwapInfo;
        newSwapInfo.displayMode = mode;
        newSwapInfo.vsync = info.vsync;
        newSwapInfo.window = wnd;
        newSwapInfo.oldSwapchain = swapchain;
        glfwWindowAllocator.Set<GLFW_Swapchain>(id.id, CoreGraphics::CreateSwapchain(newSwapInfo));
        N_MARKER_END()

        CoreGraphics::DestroySwapchain(swapchain);

        // The other windows follow the main window's pixels per unit, which a resize can change
        if (id == MainWindow)
        {
            for (const CoreGraphics::WindowId other : TrackedWindows)
            {
                if (glfwWindowAllocator.Get<GLFW_UserData>(other.id) != nullptr)
                {
                    const Math::int2 size = WindowGetSize(other);
                    WindowResize(other, size.x, size.y);
                }
            }
        }

        // notify event listeners we resized
        GLFW::GLFWDisplayDevice::Instance()->NotifyEventHandlers(DisplayEvent(DisplayEvent::WindowResized, id));

        //CoreGraphics::EndWindowResize();
    }
}

//------------------------------------------------------------------------------
/**
*/
const CoreGraphics::DisplayMode
WindowGetDisplayMode(const WindowId id)
{
    return glfwWindowAllocator.Get<GLFW_DisplayMode>(id.id);
}

//------------------------------------------------------------------------------
/**
*/
const CoreGraphics::AntiAliasQuality::Code
WindowGetAAQuality(const WindowId id)
{
    return glfwWindowAllocator.Get<GLFW_SetupInfo>(id.id).aa;
}

//------------------------------------------------------------------------------
/**
*/
const bool
WindowIsFullscreen(const WindowId id)
{
    return glfwWindowAllocator.Get<GLFW_SetupInfo>(id.id).fullscreen;
}

//------------------------------------------------------------------------------
/**
*/
const bool
WindowIsDecorated(const WindowId id)
{
    return glfwWindowAllocator.Get<GLFW_SetupInfo>(id.id).decorated;
}

//------------------------------------------------------------------------------
/**
*/
const bool
WindowIsResizable(const WindowId id)
{
    return glfwWindowAllocator.Get<GLFW_SetupInfo>(id.id).resizable;
}

//------------------------------------------------------------------------------
/**
*/
const Util::StringAtom&
WindowGetTitle(const WindowId id)
{
    return glfwWindowAllocator.Get<GLFW_SetupInfo>(id.id).title;
}

//------------------------------------------------------------------------------
/**
*/
const Util::StringAtom&
WindowGetIcon(const WindowId id)
{
    return glfwWindowAllocator.Get<GLFW_SetupInfo>(id.id).icon;
}

//------------------------------------------------------------------------------
/**
*/
const CoreGraphics::SwapchainId
WindowGetSwapchain(const WindowId id)
{
    return glfwWindowAllocator.Get<GLFW_Swapchain>(id.id);
}

} // namespace CoreGraphics

