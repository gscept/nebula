//------------------------------------------------------------------------------
//  @file automationhandler.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "neweditor/console/automationhandler.h"
#include "neweditor/api/editorfeature.h"
#include "neweditor/api/shell.h"
#include "neweditor/base/editorlog.h"
#include "appgame/gameapplication.h"
#include "imgui.h"
#include "input/inputserver.h"
#include "io/jsonwriter.h"
#include "resources/resourceserver.h"

namespace Editor
{

__ImplementClass(Editor::AutomationHandler, 'AUTH', Http::HttpRequestHandler);

// Loading counts as finished when nothing was pending for this many frames, as one resource can ask
// for the next when it arrives
static const IndexT LoadedFrames = 10;
// ImGui takes the input of a frame at the start of the next one, and shows what came of it in that one
static const IndexT InputSettleFrames = 3;
static const float DefaultTimeout = 60.0f;

//------------------------------------------------------------------------------
/**
*/
AutomationHandler::AutomationHandler() :
    core(nullptr),
    started(false)
{
    this->SetName("Automation");
    this->SetDesc("drive the editor from a program");
    this->SetRootLocation("automation");
}

//------------------------------------------------------------------------------
/**
*/
AutomationHandler::~AutomationHandler()
{
    // empty
}

//------------------------------------------------------------------------------
/**
*/
void
AutomationHandler::Setup(Shell* core, const Util::String& token)
{
    n_assert(core != nullptr);
    n_assert(!token.IsEmpty());
    this->core = core;
    this->token = token;
    this->timer.Start();
}

//------------------------------------------------------------------------------
/**
*/
void
AutomationHandler::SetScreenshotCapture(const ScreenshotCapture& capture)
{
    this->screenshotCapture = capture;
}

//------------------------------------------------------------------------------
/**
*/
void
AutomationHandler::Discard()
{
    for (IndexT i = 0; i < this->jobs.Size(); i++)
    {
        this->jobs[i].request->SetStatus(Http::HttpStatus::ServiceUnavailable);
        this->jobs[i].request->SetHandled(true);
    }
    this->jobs.Clear();
    this->started = false;
    this->core = nullptr;
}

//------------------------------------------------------------------------------
/**
*/
void
AutomationHandler::HandleRequest(const Ptr<Http::HttpRequest>& request)
{
    const Util::Dictionary<Util::String, Util::String> query = request->GetURI().ParseQuery();
    if (this->core == nullptr || !query.Contains("token") || query["token"] != this->token)
    {
        request->SetStatus(Http::HttpStatus::Forbidden);
        return;
    }

    Job job;
    job.request = request;
    const Util::Array<Util::String> path = request->GetURI().LocalPath().Tokenize("/");
    if (path.Size() > 1)
    {
        job.verb = path[1];
    }

    // The renderer captures after the frame has been drawn and completes the response then.
    if (job.verb == "screenshot")
    {
        ScreenshotCapture capture = this->screenshotCapture;
        if (!capture.IsValid())
            capture = EditorFeatureRegistry::GetScreenshotCapture();
        if (!capture.IsValid())
        {
            request->SetStatus(Http::HttpStatus::ServiceUnavailable);
            return;
        }
        request->SetDeferred(true);
        capture(request);
        return;
    }

    // the server hands out the query as it was sent, with special characters as %xx
    for (IndexT i = 0; i < query.Size(); i++)
    {
        const char* text = query.ValueAtIndex(i).AsCharPtr();
        Util::String decoded;
        while (*text != '\0')
        {
            if (text[0] == '%' && isxdigit((unsigned char)text[1]) && isxdigit((unsigned char)text[2]))
            {
                const char hex[] = { text[1], text[2], '\0' };
                const char character = (char)strtol(hex, nullptr, 16);
                if (character != '\0')
                {
                    decoded.AppendChar(character);
                }
                text += 3;
            }
            else
            {
                decoded.AppendChar(*text);
                text++;
            }
        }
        job.args.Add(query.KeyAtIndex(i), decoded);
    }

    request->SetDeferred(true);
    this->jobs.Append(job);
}

//------------------------------------------------------------------------------
/**
*/
void
AutomationHandler::Update()
{
    while (!this->jobs.IsEmpty())
    {
        Util::String error;
        bool done;
        if (!this->started)
        {
            this->started = true;
            done = this->Start(this->jobs[0], error);
        }
        else
        {
            done = this->Continue(this->jobs[0], error);
        }
        if (!done)
        {
            break;
        }

        this->Answer(this->jobs[0], error);
        this->jobs.EraseIndex(0);
        this->started = false;
    }
}

//------------------------------------------------------------------------------
/**
*/
bool
AutomationHandler::Start(Job& job, Util::String& error)
{
    job.startFrame = App::GameApplication::FrameIndex;
    job.startTime = this->timer.GetTime();
    job.stableFrames = 0;
    job.logStart = this->core->GetLog()->GetNumAppended();

    if (job.verb == "status")
    {
        return true;
    }
    else if (job.verb == "command")
    {
        Util::String command = job.args.Contains("cmd") ? job.args["cmd"] : "";
        command.Trim(" \t\r\n");
        if (command.IsEmpty())
        {
            error = "command needs cmd";
            return true;
        }
        this->core->Log(LogMessageType::N_INPUT, command);
        if (!this->core->ExecuteCommand(command))
        {
            error = "there is no such command or console variable";
        }
        return true;
    }
    else if (job.verb == "log")
    {
        job.logStart = job.args.Contains("since") && job.args["since"].IsValidInt() ? job.args["since"].AsInt() : 0;
        return true;
    }
    else if (job.verb == "wait")
    {
        const Util::String what = job.args.Contains("for") ? job.args["for"] : "";
        if (what != "frames" && what != "loaded" && what != "log")
        {
            error = "wait needs for=frames, loaded or log";
            return true;
        }
        if (what == "log" && !job.args.Contains("text"))
        {
            error = "waiting for the log needs text";
            return true;
        }
        if (job.args.Contains("since") && job.args["since"].IsValidInt())
        {
            job.logStart = job.args["since"].AsInt();
        }
        return this->Continue(job, error);
    }

    this->BuildInput(job, error);
    return !error.IsEmpty() || this->Continue(job, error);
}

//------------------------------------------------------------------------------
/**
*/
bool
AutomationHandler::Continue(Job& job, Util::String& error)
{
    const IndexT frames = App::GameApplication::FrameIndex - job.startFrame;

    if (job.verb == "wait")
    {
        const Util::String& what = job.args["for"];
        if (what == "frames")
        {
            const IndexT wanted = job.args.Contains("frames") && job.args["frames"].IsValidInt() ? job.args["frames"].AsInt() : 1;
            if (frames >= wanted)
            {
                return true;
            }
        }
        else if (what == "loaded")
        {
            job.stableFrames = Resources::ResourceServer::Instance()->HasPendingResources() ? 0 : job.stableFrames + 1;
            if (job.stableFrames >= LoadedFrames)
            {
                return true;
            }
        }
        else
        {
            const Ptr<EditorLog> log = this->core->GetLog();
            bool found = false;
            log->Enter();
            const Util::Array<LogEntry>& entries = log->GetEntries();
            const IndexT first = log->GetNumAppended() - entries.Size();
            for (IndexT i = Math::max(job.logStart - first, 0); i < entries.Size() && !found; i++)
            {
                found = entries[i].type != LogMessageType::N_INPUT && entries[i].msg.FindStringIndex(job.args["text"]) != InvalidIndex;
            }
            log->Leave();
            if (found)
            {
                return true;
            }
        }

        const float timeout = job.args.Contains("timeout") && job.args["timeout"].IsValidFloat() ? job.args["timeout"].AsFloat() : DefaultTimeout;
        if (this->timer.GetTime() - job.startTime > timeout)
        {
            error = "timed out";
            return true;
        }
        return false;
    }

    if (frames < job.input.Size())
    {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const Util::Array<Input::InputEvent>& events = job.input[frames];
        for (IndexT i = 0; i < events.Size(); i++)
        {
            if (events[i].GetType() == Input::InputEvent::MouseMove)
            {
                // ImGui gets the position from the window rather than from the input server
                const Math::vec2 pos = events[i].GetAbsMousePos();
                ImGui::GetIO().AddMousePosEvent(viewport->Pos.x + pos.x, viewport->Pos.y + pos.y);
            }
            Input::InputServer::Instance()->PutEvent(events[i]);
        }
    }
    return frames >= job.input.Size() + InputSettleFrames;
}

//------------------------------------------------------------------------------
/**
    Presses and releases are frames apart, because code that looks at the state of a button once a
    frame would miss one that came and went within a frame.
*/
void
AutomationHandler::BuildInput(Job& job, Util::String& error) const
{
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    Input::InputEvent event;

    // the held modifiers are pressed as keys of their own, like on a keyboard
    Util::Array<Input::Key::Code> modKeys;
    Input::Modifier::Code mods = Input::Modifier::NoModifier;
    if (job.args.Contains("mods"))
    {
        const Util::Array<Util::String> names = job.args["mods"].Tokenize("+, ");
        for (IndexT i = 0; i < names.Size(); i++)
        {
            if (names[i] == "ctrl")
            {
                modKeys.Append(Input::Key::LeftControl);
                mods |= Input::Modifier::LeftControlModifier;
            }
            else if (names[i] == "shift")
            {
                modKeys.Append(Input::Key::LeftShift);
                mods |= Input::Modifier::LeftShiftModifier;
            }
            else if (names[i] == "alt")
            {
                modKeys.Append(Input::Key::LeftMenu);
                mods |= Input::Modifier::LeftAltModifier;
            }
            else
            {
                error = Util::String("unknown modifier ") + names[i];
                return;
            }
        }
    }
    event.SetMods(mods);

    if (job.verb == "text")
    {
        if (!job.args.Contains("text"))
        {
            error = "text needs text";
            return;
        }
        const Util::String& text = job.args["text"];
        Util::Array<Input::InputEvent> frame;
        event.SetType(Input::InputEvent::Character);
        for (IndexT i = 0; i < text.Length(); i++)
        {
            // the engine's character events are single bytes
            if ((unsigned char)text[i] < ' ' || (unsigned char)text[i] > '~')
            {
                error = "text can only have printable ascii characters";
                return;
            }
            event.SetChar(text[i]);
            frame.Append(event);
        }
        job.input.Append(frame);
        return;
    }

    Util::Array<Input::InputEvent> press;
    Util::Array<Input::InputEvent> release;
    IndexT count = 1;
    IndexT moves = 0;
    Math::vec2 from(0.0f, 0.0f);
    Math::vec2 to(0.0f, 0.0f);

    if (job.verb == "key")
    {
        if (!job.args.Contains("key") || !Input::Key::IsKeyName(job.args["key"]))
        {
            error = "key needs the name of a key, like S, Return, Escape or F5";
            return;
        }
        event.SetKey(Input::Key::FromString(job.args["key"]));
        event.SetType(Input::InputEvent::KeyDown);
        press.Append(event);
        event.SetType(Input::InputEvent::KeyUp);
        release.Append(event);
    }
    else if (job.verb == "move" || job.verb == "click" || job.verb == "drag" || job.verb == "wheel")
    {
        const char* names[] = { "x", "y", "tox", "toy" };
        float values[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        const IndexT numNames = job.verb == "drag" ? 4 : 2;
        for (IndexT i = 0; i < numNames; i++)
        {
            const float limit = i % 2 == 0 ? size.x : size.y;
            if (job.args.Contains(names[i]) && job.args[names[i]].IsValidFloat())
            {
                values[i] = job.args[names[i]].AsFloat();
            }
            else
            {
                error = Util::String(job.verb) + " needs " + names[i];
                return;
            }
            if (values[i] < 0.0f || values[i] >= limit)
            {
                error.Format("%s is outside of the window, which is %d x %d", names[i], (int)size.x, (int)size.y);
                return;
            }
        }
        from.set(values[0], values[1]);
        to = numNames == 4 ? Math::vec2(values[2], values[3]) : from;

        event.SetType(Input::InputEvent::MouseMove);
        event.SetAbsMousePos(from);
        event.SetNormMousePos(Math::vec2(from.x / size.x, from.y / size.y));
        job.input.Append(Util::Array<Input::InputEvent>());
        job.input.Back().Append(event);
        if (job.verb == "move")
        {
            return;
        }

        if (job.verb == "wheel")
        {
            const int amount = job.args.Contains("amount") && job.args["amount"].IsValidInt() ? job.args["amount"].AsInt() : 0;
            if (amount == 0 || Math::abs(amount) > 100)
            {
                error = "wheel needs an amount from -100 to 100, negative is down";
                return;
            }
            event.SetType(amount > 0 ? Input::InputEvent::MouseWheelForward : Input::InputEvent::MouseWheelBackward);
            for (IndexT i = 0; i < Math::abs(amount); i++)
            {
                job.input.Append(Util::Array<Input::InputEvent>());
                job.input.Back().Append(event);
            }
            return;
        }

        const Util::String button = job.args.Contains("button") ? job.args["button"] : "left";
        if (button != "left" && button != "right" && button != "middle")
        {
            error = "button can be left, right or middle";
            return;
        }
        event.SetMouseButton(button == "left" ? Input::MouseButton::LeftButton :
            button == "right" ? Input::MouseButton::RightButton : Input::MouseButton::MiddleButton);
        event.SetType(Input::InputEvent::MouseButtonDown);
        press.Append(event);
        event.SetAbsMousePos(to);
        event.SetNormMousePos(Math::vec2(to.x / size.x, to.y / size.y));
        event.SetType(Input::InputEvent::MouseButtonUp);
        release.Append(event);

        if (job.verb == "drag")
        {
            moves = job.args.Contains("frames") && job.args["frames"].IsValidInt() ? Math::clamp(job.args["frames"].AsInt(), 1, 600) : 15;
        }
        else if (job.args.Contains("count") && job.args["count"].IsValidInt())
        {
            count = Math::clamp(job.args["count"].AsInt(), 1, 3);
        }
        // the frame in between lets the widget under the mouse notice it before the press
        job.input.Append(Util::Array<Input::InputEvent>());
    }
    else
    {
        error = Util::String("there is no /automation/") + job.verb;
        return;
    }

    Input::InputEvent modEvent;
    modEvent.SetMods(mods);
    modEvent.SetType(Input::InputEvent::KeyDown);
    for (IndexT i = 0; i < modKeys.Size(); i++)
    {
        modEvent.SetKey(modKeys[i]);
        job.input.Append(Util::Array<Input::InputEvent>());
        job.input.Back().Append(modEvent);
    }
    for (IndexT i = 0; i < count; i++)
    {
        job.input.Append(press);
        job.input.Append(Util::Array<Input::InputEvent>());
        for (IndexT j = 1; j <= moves; j++)
        {
            const Math::vec2 pos = from + (to - from) * ((float)j / (float)moves);
            Input::InputEvent move;
            move.SetType(Input::InputEvent::MouseMove);
            move.SetMods(mods);
            move.SetAbsMousePos(pos);
            move.SetNormMousePos(Math::vec2(pos.x / size.x, pos.y / size.y));
            job.input.Append(Util::Array<Input::InputEvent>());
            job.input.Back().Append(move);
        }
        job.input.Append(release);
        job.input.Append(Util::Array<Input::InputEvent>());
    }
    modEvent.SetType(Input::InputEvent::KeyUp);
    for (IndexT i = 0; i < modKeys.Size(); i++)
    {
        modEvent.SetKey(modKeys[i]);
        job.input.Append(Util::Array<Input::InputEvent>());
        job.input.Back().Append(modEvent);
    }
}

//------------------------------------------------------------------------------
/**
    The status is OK also when the request failed, as the server replaces the content of any other
    status with its own.
*/
void
AutomationHandler::Answer(const Job& job, const Util::String& error)
{
    const Ptr<IO::Stream>& stream = job.request->GetResponseContentStream();
    stream->SetMediaType(IO::MediaType("application/json"));
    Ptr<IO::JsonWriter> writer = IO::JsonWriter::Create();
    writer->SetStream(stream);
    if (!writer->Open())
    {
        job.request->SetStatus(Http::HttpStatus::InternalServerError);
        job.request->SetHandled(true);
        return;
    }

    writer->Add(error.IsEmpty(), "ok");
    writer->Add(error, "error");
    writer->Add((int)App::GameApplication::FrameIndex, "frame");
    if (job.verb == "status")
    {
        const ImVec2 size = ImGui::GetIO().DisplaySize;
        writer->Add(Resources::ResourceServer::Instance()->HasPendingResources(), "loading");
        writer->Add((int)size.x, "width");
        writer->Add((int)size.y, "height");
    }

    writer->BeginArray("log");
    const Ptr<EditorLog> log = this->core->GetLog();
    log->Enter();
    const Util::Array<LogEntry>& entries = log->GetEntries();
    const IndexT numAppended = log->GetNumAppended();
    for (IndexT i = Math::max(job.logStart - (numAppended - entries.Size()), 0); i < entries.Size(); i++)
    {
        writer->BeginObject();
        writer->Add(Util::String(EditorLog::Tag(entries[i].type)), "type");
        writer->Add(entries[i].msg, "text");
        writer->End();
    }
    log->Leave();
    writer->End();
    writer->Add((int)numAppended, "lognext");
    writer->Close();

    job.request->SetStatus(Http::HttpStatus::OK);
    job.request->SetHandled(true);
}

} // namespace Editor
