//------------------------------------------------------------------------------
//  rmluifeatureunit.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "render/stdneb.h"
#include "rmluifeatureunit.h"
#include "rmlui/rmluicontext.h"
#include "rmlui/rmluidatabinding.h"
#include "graphics/graphicsserver.h"
#include "coregraphics/window.h"
#include "coregraphics/swapchain.h"
#include "frame/default.h"
#include "framesync/framesynctimer.h"
#include "appgame/gameapplication.h"
#include "game/world.h"
#include "input/inputevent.h"
#if WITH_SCRIPT_TESTS
#include "nsharp/nsconfig.h"
#endif

#include "testrmluicomponents.h"

#include <RmlUi/Core.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>

namespace Tests
{

__ImplementClass(Tests::RmlUiFeatureUnit, 'RMFU', Game::FeatureUnit);

static Game::Entity testPlayer;

#if WITH_SCRIPT_TESTS
//------------------------------------------------------------------------------
/**
    The player entity, for the C# test plugin to bind
*/
NEBULA_EXPORT uint64_t
RmlUiTestPlayer()
{
    return (uint64_t)(Ids::Id64)testPlayer;
}
#endif

namespace
{

/// counts clicks on the test button
class ClickListener : public Rml::EventListener
{
public:
    void ProcessEvent(Rml::Event& event) override
    {
        this->count++;
        Rml::Element* label = event.GetTargetElement()->GetOwnerDocument()->GetElementById("count");
        if (label != nullptr)
        {
            label->SetInnerRML(Rml::CreateString("clicked %d times", this->count));
        }
    }
    int count = 0;
};
ClickListener clickListener;

//------------------------------------------------------------------------------
/**
*/
void
SendInput(Input::InputEvent::Type type, Math::vec2 pos = Math::vec2(0), Input::Key::Code key = Input::Key::InvalidKey, Input::Char c = 0)
{
    Input::InputEvent event;
    event.SetType(type);
    event.SetAbsMousePos(pos);
    event.SetMouseButton(Input::MouseButton::LeftButton);
    event.SetKey(key);
    event.SetChar(c);
    RmlUi::RmlUiContext::ProcessInput(event);
}

//------------------------------------------------------------------------------
/**
    Moves the mouse onto the element and clicks it, through the same path real input takes
*/
void
ClickElement(Rml::Element* element)
{
    const Rml::Vector2f center = element->GetAbsoluteOffset(Rml::BoxArea::Border) + element->GetBox().GetSize(Rml::BoxArea::Border) * 0.5f;
    const Math::vec2 pos(center.x, center.y);
    SendInput(Input::InputEvent::MouseMove, pos);
    SendInput(Input::InputEvent::MouseButtonDown, pos);
    SendInput(Input::InputEvent::MouseButtonUp, pos);
}

//------------------------------------------------------------------------------
/**
*/
Rml::String
TextOf(Rml::ElementDocument* document, const char* id)
{
    Rml::Element* element = document->GetElementById(id);
    n_assert(element != nullptr);
    return element->GetInnerRML();
}

} // namespace

//------------------------------------------------------------------------------
/**
*/
RmlUiFeatureUnit::RmlUiFeatureUnit()
{
}

//------------------------------------------------------------------------------
/**
*/
RmlUiFeatureUnit::~RmlUiFeatureUnit()
{
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiFeatureUnit::OnAttach()
{
    this->RegisterComponentType<Tests::PlayerStats>();
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiFeatureUnit::OnActivate()
{
    FeatureUnit::OnActivate();
    this->selfTest = App::GameApplication::Instance()->GetCmdLineArgs().GetBoolFlag("-selftest");

    // a player entity whose stats the HUD shows
    Game::World* world = Game::GetWorld(WORLD_DEFAULT);
    this->player = world->CreateEntity();
    world->AddComponent<Tests::PlayerStats>(this->player);
    testPlayer = this->player;

    // the data model and its bindings have to exist before the document that uses them is loaded
    RmlUi::RmlUiContext::GetContext()->CreateDataModel("game");
    this->binding = RmlUi::BindComponent<Tests::PlayerStats>("game", "player", world, this->player);

    RmlUi::RmlUiContext::LoadFontFace("proj:tests/testrmlui/data/LatoLatin-Regular.ttf");
    RmlUi::RmlUiContext::LoadFontFace("proj:tests/testrmlui/data/LatoLatin-Bold.ttf");
    this->document = RmlUi::RmlUiContext::LoadDocument("proj:tests/testrmlui/data/hello.rml");
    if (this->document != nullptr)
    {
        if (Rml::Element* button = this->document->GetElementById("clicker"))
        {
            button->AddEventListener(Rml::EventId::Click, &clickListener);
        }
        this->document->Show();
    }

    // nothing else presents the frame when running without the editor
    Graphics::GraphicsServer::Instance()->AddEndFrameCall([](IndexT frameIndex, IndexT bufferIndex)
    {
        CoreGraphics::SwapchainId swapchain = CoreGraphics::WindowGetSwapchain(CoreGraphics::MainWindow);
        CoreGraphics::SwapchainSwap(swapchain);
        CoreGraphics::QueueType queue = CoreGraphics::SwapchainGetQueueType(swapchain);

        CoreGraphics::CmdBufferId cmdBuf = CoreGraphics::SwapchainAllocateCmds(swapchain);
        CoreGraphics::CmdBufferBeginInfo beginInfo;
        beginInfo.submitDuringPass = false;
        beginInfo.resubmittable = false;
        beginInfo.submitOnce = true;
        CoreGraphics::CmdBeginRecord(cmdBuf, beginInfo);
        CoreGraphics::CmdBeginMarker(cmdBuf, NEBULA_MARKER_TURQOISE, "Swap");

        FrameScript_default::Synchronize("Present_Sync", cmdBuf, CoreGraphics::GraphicsQueueType, { { (FrameScript_default::TextureIndex)FrameScript_default::Export_ColorBuffer.index, CoreGraphics::PipelineStage::TransferRead } }, nullptr);
        CoreGraphics::SwapchainCopy(swapchain, cmdBuf, FrameScript_default::Export_ColorBuffer.tex);

        CoreGraphics::CmdEndMarker(cmdBuf);
        CoreGraphics::CmdFinishQueries(cmdBuf);
        CoreGraphics::CmdEndRecord(cmdBuf);
        CoreGraphics::SubmitCommandBuffers(
            { cmdBuf }
            , queue
            , { FrameScript_default::Submission_Scene }
#if NEBULA_GRAPHICS_DEBUG
            , "Swap"
#endif
        );
        CoreGraphics::DeferredDestroyCmdBuffer(cmdBuf);
    });
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiFeatureUnit::OnDeactivate()
{
    // GraphicsFeatureUnit deactivates first and RmlUi closes every document when it shuts down
    this->document = nullptr;
    FeatureUnit::OnDeactivate();
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiFeatureUnit::OnBeginFrame()
{
    FeatureUnit::OnBeginFrame();
    this->frame++;

    Game::World* world = Game::GetWorld(WORLD_DEFAULT);
    if (this->selfTest)
    {
        // each step runs on its own frame, so the data model has updated its views and RmlUi has laid out
        // the document between them
        if (this->document == nullptr)
        {
            this->Check(false, "document loaded");
            App::GameApplication::Instance()->SetQuitRequested(true);
            return;
        }

        switch (this->frame)
        {
        case 10:
        {
            // component -> UI, the initial values
            this->Check(TextOf(this->document, "pname") == "Hero", "component string shows in the document");
            this->Check(TextOf(this->document, "plevel") == "3", "component int shows in the document");
            this->Check(TextOf(this->document, "palive") == "alive", "component bool drives a data expression");
            this->Check(TextOf(this->document, "ppos") == "1.0, 2.0, 3.0", "component vec3 members show in the document");

            // the game changes the component
            Tests::PlayerStats stats = world->GetComponent<Tests::PlayerStats>(this->player);
            stats.health = 42.0f;
            stats.alive = false;
            world->SetComponent(this->player, stats);
            break;
        }
        case 12:
        {
            this->Check(TextOf(this->document, "phealth") == "42.0", "game change to a float shows in the document");
            this->Check(TextOf(this->document, "palive") == "dead", "game change to a bool updates the expression");

            // hover and click go through RmlUiContext::ProcessInput
            Rml::Element* heal = this->document->GetElementById("heal");
            ClickElement(heal);
            this->Check(heal->IsPseudoClassSet("hover"), "mouse move sets :hover");
            break;
        }
        case 14:
        {
            // UI -> component, data-event-click assigns through the binding
            const Tests::PlayerStats stats = world->GetComponent<Tests::PlayerStats>(this->player);
            this->Check(stats.health == stats.maxHealth, "data-event-click writes the component");

            // focus the text field and type at its end
            Rml::Element* input = this->document->GetElementById("pnameinput");
            ClickElement(input);
            this->Check(this->document->GetFocusLeafNode() == input, "clicking the text field focuses it");
            SendInput(Input::InputEvent::KeyDown, Math::vec2(0), Input::Key::End);
            SendInput(Input::InputEvent::KeyUp, Math::vec2(0), Input::Key::End);
            SendInput(Input::InputEvent::Character, Math::vec2(0), Input::Key::InvalidKey, 'X');
            SendInput(Input::InputEvent::KeyDown, Math::vec2(0), Input::Key::Back);
            SendInput(Input::InputEvent::KeyUp, Math::vec2(0), Input::Key::Back);
            SendInput(Input::InputEvent::Character, Math::vec2(0), Input::Key::InvalidKey, '!');
            break;
        }
        case 16:
        {
            auto* input = static_cast<Rml::ElementFormControlInput*>(this->document->GetElementById("pnameinput"));
            this->Check(input->GetValue() == "Hero!", "typing edits the text field (end, char, backspace, char)");
            const Tests::PlayerStats stats = world->GetComponent<Tests::PlayerStats>(this->player);
            this->Check(stats.name == "Hero!", "data-value writes the component string");
            this->Check(TextOf(this->document, "pname") == "Hero!", "the edited string shows in the document");

            // the debugger toggles and renders without errors
            RmlUi::RmlUiContext::SetDebuggerVisible(true);
            this->Check(RmlUi::RmlUiContext::IsDebuggerVisible(), "debugger shows");
            break;
        }
        case 18:
        {
            RmlUi::RmlUiContext::SetDebuggerVisible(false);
            this->Check(!RmlUi::RmlUiContext::IsDebuggerVisible(), "debugger hides");
#if WITH_SCRIPT_TESTS
            // what the C# plugin (scripttests/Main.cs) built through Nebula.Ui
            Rml::ElementDocument* script = RmlUi::RmlUiContext::GetContext()->GetDocument("script");
            this->Check(script != nullptr && script->IsVisible(), "C# loaded and showed a document");
            if (script == nullptr)
            {
                // the plugin didn't load, the rest of the script checks have nothing to check
                this->frame = 25;
                break;
            }
            this->Check(TextOf(script, "scripttitle") == "Hello from C#", "C# set inner RML");
            this->Check(TextOf(script, "scriptname") == "Hero!", "C# bound a component to its data model");
            ClickElement(script->GetElementById("scriptbutton"));
            ClickElement(script->GetElementById("scriptbutton"));
            ClickElement(script->GetElementById("scriptrename"));
#endif
            break;
        }
#if WITH_SCRIPT_TESTS
        case 20:
        {
            Rml::ElementDocument* script = RmlUi::RmlUiContext::GetContext()->GetDocument("script");
            n_assert(script != nullptr);
            this->Check(TextOf(script, "scriptcount") == "2 clicks", "C# click listener runs");
            this->Check(TextOf(script, "scriptstatus") == "event from scriptrename", "C# data event runs");

            // the listener disposed itself after two clicks
            ClickElement(script->GetElementById("scriptbutton"));

            // take away an element the script holds on to
            Rml::Element* parent = script->GetElementById("scripttempparent");
            parent->RemoveChild(parent->GetFirstChild());
            break;
        }
        case 22:
        {
            Rml::ElementDocument* script = RmlUi::RmlUiContext::GetContext()->GetDocument("script");
            n_assert(script != nullptr);
            this->Check(TextOf(script, "scriptcount") == "2 clicks", "a disposed C# listener stops");
            ClickElement(script->GetElementById("scriptcheck"));
            break;
        }
        case 24:
        {
            Rml::ElementDocument* script = RmlUi::RmlUiContext::GetContext()->GetDocument("script");
            n_assert(script != nullptr);
            this->Check(TextOf(script, "scriptvalid") == "gone", "a C# element handle reads invalid once the element is gone");
            break;
        }
#endif
        case 26:
        {
            // a binding follows its entity: point it at another one
            Game::Entity other = world->CreateEntity();
            world->AddComponent<Tests::PlayerStats>(other);
            Tests::PlayerStats stats = world->GetComponent<Tests::PlayerStats>(other);
            stats.name = "Villain";
            world->SetComponent(other, stats);
            RmlUi::SetBindingEntity(this->binding, other);
            break;
        }
        case 28:
        {
            this->Check(TextOf(this->document, "pname") == "Villain", "a binding follows SetBindingEntity");
            n_printf("[selftest] %s, %d failed\n", this->failures == 0 ? "ALL PASSED" : "FAILED", this->failures);
            App::GameApplication::Instance()->SetQuitRequested(true);
            break;
        }
        default:
            break;
        }
        return;
    }

    // the game side of the HUD: the player loses health over time
    Tests::PlayerStats stats = world->GetComponent<Tests::PlayerStats>(this->player);
    const float dt = (float)FrameSync::FrameSyncTimer::Instance()->GetFrameTime();
    stats.health = Math::max(0.0f, stats.health - dt * 5.0f);
    stats.alive = stats.health > 0.0f;
    stats.position.x += dt;
    world->SetComponent(this->player, stats);
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiFeatureUnit::Check(bool passed, const char* what)
{
    n_printf("[selftest] %s %s\n", passed ? "PASS" : "FAIL", what);
    if (!passed)
    {
        this->failures++;
    }
}

} // namespace Tests
