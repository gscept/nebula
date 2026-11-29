//------------------------------------------------------------------------------
//  rmluicontext.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "render/stdneb.h"
#include "rmluicontext.h"
#include "rmluiinputhandler.h"
#include "backend/rmluirenderinterface.h"
#include "backend/rmluisysteminterface.h"
#include "backend/rmluifileinterface.h"
#include "input/inputserver.h"
#include "input/keyboard.h"
#include "graphics/graphicsserver.h"
#include "coregraphics/window.h"
#include "frame/default.h"

#include <RmlUi/Core.h>
#include <RmlUi/Debugger.h>

namespace RmlUi
{

namespace
{

struct State
{
    RmlUiRenderInterface renderInterface;
    RmlUiSystemInterface systemInterface;
    RmlUiFileInterface fileInterface;
    Rml::Context* context = nullptr;
    Ptr<RmlUiInputHandler> inputHandler;
    bool initialized = false;
    bool debuggerInitialized = false;
};
State* state = nullptr;

//------------------------------------------------------------------------------
/**
*/
int
GetKeyModifiers()
{
    int modifiers = 0;
    const Ptr<Input::Keyboard>& kb = Input::InputServer::Instance()->GetDefaultKeyboard();
    if (kb->KeyPressed(Input::Key::Shift))
        modifiers |= Rml::Input::KM_SHIFT;
    if (kb->KeyPressed(Input::Key::Control))
        modifiers |= Rml::Input::KM_CTRL;
    if (kb->KeyPressed(Input::Key::Menu))
        modifiers |= Rml::Input::KM_ALT;
    if (kb->KeyPressed(Input::Key::LeftWindows) || kb->KeyPressed(Input::Key::RightWindows))
        modifiers |= Rml::Input::KM_META;
    return modifiers;
}

//------------------------------------------------------------------------------
/**
*/
Rml::Input::KeyIdentifier
ToRmlKey(Input::Key::Code code)
{
    using namespace Rml::Input;
    using Input::Key;

    if (code >= Key::A && code <= Key::Z)
        return (KeyIdentifier)(KI_A + (code - Key::A));
    if (code >= Key::Key0 && code <= Key::Key9)
        return (KeyIdentifier)(KI_0 + (code - Key::Key0));
    if (code >= Key::NumPad0 && code <= Key::NumPad9)
        return (KeyIdentifier)(KI_NUMPAD0 + (code - Key::NumPad0));
    if (code >= Key::F1 && code <= Key::F12)
        return (KeyIdentifier)(KI_F1 + (code - Key::F1));

    switch (code)
    {
    case Key::Back:         return KI_BACK;
    case Key::Tab:          return KI_TAB;
    case Key::Clear:        return KI_CLEAR;
    case Key::Return:       return KI_RETURN;
    case Key::Pause:        return KI_PAUSE;
    case Key::Capital:      return KI_CAPITAL;
    case Key::Escape:       return KI_ESCAPE;
    case Key::Space:        return KI_SPACE;
    case Key::PageUp:       return KI_PRIOR;
    case Key::PageDown:     return KI_NEXT;
    case Key::End:          return KI_END;
    case Key::Home:         return KI_HOME;
    case Key::Left:         return KI_LEFT;
    case Key::Right:        return KI_RIGHT;
    case Key::Up:           return KI_UP;
    case Key::Down:         return KI_DOWN;
    case Key::Insert:       return KI_INSERT;
    case Key::Delete:       return KI_DELETE;
    case Key::Snapshot:     return KI_SNAPSHOT;
    case Key::LeftWindows:  return KI_LWIN;
    case Key::RightWindows: return KI_RWIN;
    case Key::Apps:         return KI_APPS;
    case Key::Multiply:     return KI_MULTIPLY;
    case Key::Add:          return KI_ADD;
    case Key::Subtract:     return KI_SUBTRACT;
    case Key::Separator:    return KI_SEPARATOR;
    case Key::Decimal:      return KI_DECIMAL;
    case Key::Divide:       return KI_DIVIDE;
    case Key::NumLock:      return KI_NUMLOCK;
    case Key::ScrollLock:   return KI_SCROLL;
    case Key::Semicolon:    return KI_OEM_1;
    case Key::Slash:        return KI_OEM_2;
    case Key::Tilde:        return KI_OEM_3;
    case Key::LeftBracket:  return KI_OEM_4;
    case Key::BackSlash:    return KI_OEM_5;
    case Key::RightBracket: return KI_OEM_6;
    case Key::Quote:        return KI_OEM_7;
    case Key::Comma:        return KI_OEM_COMMA;
    case Key::Period:       return KI_OEM_PERIOD;
    case Key::Minus:        return KI_OEM_MINUS;
    case Key::Equality:     return KI_OEM_PLUS;
    case Key::Shift:
    case Key::LeftShift:    return KI_LSHIFT;
    case Key::RightShift:   return KI_RSHIFT;
    case Key::Control:
    case Key::LeftControl:  return KI_LCONTROL;
    case Key::RightControl: return KI_RCONTROL;
    case Key::Menu:
    case Key::LeftMenu:     return KI_LMENU;
    case Key::RightMenu:    return KI_RMENU;
    default:                return KI_UNKNOWN;
    }
}

//------------------------------------------------------------------------------
/**
*/
int
ToRmlMouseButton(Input::MouseButton::Code button)
{
    switch (button)
    {
    case Input::MouseButton::LeftButton:    return 0;
    case Input::MouseButton::RightButton:   return 1;
    case Input::MouseButton::MiddleButton:  return 2;
    default:                                return -1;
    }
}

} // namespace

__ImplementPluginContext(RmlUiContext)

//------------------------------------------------------------------------------
/**
*/
RmlUiContext::RmlUiContext()
{
}

//------------------------------------------------------------------------------
/**
*/
RmlUiContext::~RmlUiContext()
{
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiContext::Create()
{
    n_assert(state == nullptr);
    n_assert(FrameSync::FrameSyncTimer::HasInstance());
    state = new State;

    __bundle.OnViewportResized = RmlUiContext::OnViewportResized;
    Graphics::GraphicsServer::Instance()->RegisterGraphicsContext(&__bundle, &__state);

    Rml::SetRenderInterface(&state->renderInterface);
    Rml::SetSystemInterface(&state->systemInterface);
    Rml::SetFileInterface(&state->fileInterface);
    if (!Rml::Initialise())
    {
        n_warning("RmlUi: failed to initialise\n");
        return;
    }
    state->initialized = true;

    state->renderInterface.Setup();

    const CoreGraphics::DisplayMode mode = CoreGraphics::WindowGetDisplayMode(CoreGraphics::MainWindow);
    state->context = Rml::CreateContext("main", Rml::Vector2i(mode.GetWidth(), mode.GetHeight()));
    n_assert(state->context != nullptr);

    FrameScript_default::RegisterSubgraphPipelines_StaticUIToBackbuffer_Render([](const CoreGraphics::RenderPassId pass)
    {
        state->renderInterface.CreatePipeline(pass);
    });
    FrameScript_default::RegisterSubgraph_StaticUIToBackbuffer_Render([](const CoreGraphics::CmdBufferId cmdBuf, const CoreGraphics::QueueType queue, const Math::rectangle<int>& viewport, const IndexT frame, const IndexT bufferIndex)
    {
        RmlUiContext::Render(cmdBuf, viewport, frame, bufferIndex);
    });

    state->inputHandler = RmlUiInputHandler::Create();
    Input::InputServer::Instance()->AttachInputHandler(Input::InputPriority::Gui, state->inputHandler.upcast<Input::InputHandler>());
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiContext::Discard()
{
    if (state == nullptr)
        return;

    if (state->inputHandler.isvalid())
    {
        Input::InputServer::Instance()->RemoveInputHandler(state->inputHandler.upcast<Input::InputHandler>());
        state->inputHandler = nullptr;
    }

    if (state->initialized)
    {
        if (state->debuggerInitialized)
            Rml::Debugger::Shutdown();
        // releases all documents, geometry and textures through the render interface
        Rml::Shutdown();
        state->renderInterface.Discard();
    }

    delete state;
    state = nullptr;
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiContext::FrameUpdate(const Graphics::FrameContext& ctx)
{
    if (state == nullptr || state->context == nullptr)
        return;
    state->context->Update();
}

//------------------------------------------------------------------------------
/**
*/
bool
RmlUiContext::LoadFontFace(const Util::String& path, bool fallback)
{
    n_assert(state != nullptr && state->initialized);
    return Rml::LoadFontFace(path.AsCharPtr(), fallback);
}

//------------------------------------------------------------------------------
/**
*/
Rml::ElementDocument*
RmlUiContext::LoadDocument(const Util::String& path)
{
    n_assert(state != nullptr && state->context != nullptr);
    Rml::ElementDocument* document = state->context->LoadDocument(path.AsCharPtr());
    if (document == nullptr)
        n_warning("RmlUi: failed to load document '%s'\n", path.AsCharPtr());
    return document;
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiContext::CloseDocument(Rml::ElementDocument* document)
{
    // after Discard, RmlUi has shut down and already destroyed every document
    if (document != nullptr && state != nullptr && state->initialized)
        document->Close();
}

//------------------------------------------------------------------------------
/**
*/
Rml::Context*
RmlUiContext::GetContext()
{
    return state != nullptr ? state->context : nullptr;
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiContext::SetDebuggerVisible(bool visible)
{
    if (state == nullptr || state->context == nullptr)
        return;
    if (!state->debuggerInitialized)
    {
        if (!visible)
            return;
        state->debuggerInitialized = Rml::Debugger::Initialise(state->context);
    }
    Rml::Debugger::SetVisible(visible);
}

//------------------------------------------------------------------------------
/**
*/
bool
RmlUiContext::IsDebuggerVisible()
{
    return state != nullptr && state->debuggerInitialized && Rml::Debugger::IsVisible();
}

//------------------------------------------------------------------------------
/**
    RmlUi's Process* calls return true when the event was NOT consumed
*/
bool
RmlUiContext::ProcessInput(const Input::InputEvent& inputEvent)
{
    if (state == nullptr || state->context == nullptr)
        return false;

    Rml::Context* context = state->context;
    const int modifiers = GetKeyModifiers();

    switch (inputEvent.GetType())
    {
    case Input::InputEvent::KeyDown:
    {
        const Rml::Input::KeyIdentifier key = ToRmlKey(inputEvent.GetKey());
        if (key == Rml::Input::KI_F8 && (modifiers & Rml::Input::KM_CTRL))
        {
            SetDebuggerVisible(!IsDebuggerVisible());
            return true;
        }
        return key != Rml::Input::KI_UNKNOWN && !context->ProcessKeyDown(key, modifiers);
    }
    case Input::InputEvent::KeyUp:
    {
        const Rml::Input::KeyIdentifier key = ToRmlKey(inputEvent.GetKey());
        return key != Rml::Input::KI_UNKNOWN && !context->ProcessKeyUp(key, modifiers);
    }
    case Input::InputEvent::Character:
    {
        const Rml::Character c = (Rml::Character)inputEvent.GetChar();
        // control characters are handled as key events
        if ((char32_t)c < 32 || (char32_t)c == 127)
            return false;
        return !context->ProcessTextInput(c);
    }
    case Input::InputEvent::MouseMove:
    {
        const Math::vec2& pos = inputEvent.GetAbsMousePos();
        return !context->ProcessMouseMove((int)pos.x, (int)pos.y, modifiers);
    }
    case Input::InputEvent::MouseButtonDown:
    {
        const int button = ToRmlMouseButton(inputEvent.GetMouseButton());
        return button >= 0 && !context->ProcessMouseButtonDown(button, modifiers);
    }
    case Input::InputEvent::MouseButtonUp:
    {
        const int button = ToRmlMouseButton(inputEvent.GetMouseButton());
        return button >= 0 && !context->ProcessMouseButtonUp(button, modifiers);
    }
    case Input::InputEvent::MouseWheelForward:
        return !context->ProcessMouseWheel(-1.0f, modifiers);
    case Input::InputEvent::MouseWheelBackward:
        return !context->ProcessMouseWheel(1.0f, modifiers);
    case Input::InputEvent::AppLoseFocus:
        context->ProcessMouseLeave();
        return false;
    default:
        return false;
    }
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiContext::Render(const CoreGraphics::CmdBufferId cmdBuf, const Math::rectangle<int>& viewport, const IndexT frame, const IndexT bufferIndex)
{
    if (state == nullptr || state->context == nullptr)
        return;

    const Rml::Vector2i dims(viewport.width(), viewport.height());
    if (state->context->GetDimensions() != dims)
        state->context->SetDimensions(dims);

    N_CMD_SCOPE(cmdBuf, NEBULA_MARKER_GRAPHICS, "RmlUi");
    state->renderInterface.BeginFrame(cmdBuf, viewport, bufferIndex);
    state->context->Render();
    state->renderInterface.EndFrame();
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiContext::OnViewportResized(const uint framescriptHash, SizeT width, SizeT height)
{
    if (state != nullptr && state->context != nullptr)
        state->context->SetDimensions(Rml::Vector2i(width, height));
}

} // namespace RmlUi
