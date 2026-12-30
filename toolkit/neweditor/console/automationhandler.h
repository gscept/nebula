#pragma once
//------------------------------------------------------------------------------
/**
    @class Editor::AutomationHandler

    Lets a program drive the editor over the debug http server: run console commands, wait for
    something and send mouse and key input. It is on when the editor is started with
    --automation <token>, and only takes requests that carry the token, because any web page open on
    the machine can send requests to the server too.

    The requests are GET requests. Every answer is a json object with ok, error, frame, log (what the
    editor logged while the request ran) and lognext (the number of the next log entry).

    - /automation/status                                    also has loading, width and height
    - /automation/command?cmd=                              run a console command
    - /automation/log?since=                                the log from an entry number on
    - /automation/wait?for=frames|loaded|log&frames=&text=&since=&timeout=
    - /automation/screenshot                                the main window as a png instead of json
    - /automation/move?x=&y=
    - /automation/click?x=&y=&button=&count=&mods=
    - /automation/drag?x=&y=&tox=&toy=&button=&frames=&mods=
    - /automation/wheel?x=&y=&amount=
    - /automation/key?key=&mods=
    - /automation/text?text=

    Positions are pixels of the main window, which are the pixels of the screenshot. Input goes to the
    input server and ImGui, not through the window system, so it works without a focused window and
    doesn't move the user's mouse.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "http/httprequesthandler.h"
#include "input/inputevent.h"
#include "neweditor/api/screenshot.h"
#include "timing/timer.h"
#include "util/array.h"
#include "util/dictionary.h"
#include "util/string.h"

namespace Editor
{

class Shell;

class AutomationHandler : public Http::HttpRequestHandler
{
    __DeclareClass(AutomationHandler)
public:
    AutomationHandler();
    virtual ~AutomationHandler();

    /// only requests with this token are taken
    void Setup(Shell* core, const Util::String& token);
    /// set the host callback used for screenshot requests
    void SetScreenshotCapture(const ScreenshotCapture& capture);
    /// drop the requests that are not answered yet
    void Discard();

    /// run what was requested. Called once a frame, where a command file runs its commands
    void Update();

private:
    /// one request, they run one after the other
    struct Job
    {
        Ptr<Http::HttpRequest> request;
        Util::String verb;
        Util::Dictionary<Util::String, Util::String> args;
        IndexT startFrame;
        Timing::Time startTime;
        IndexT logStart;
        IndexT stableFrames;
        /// input events, each array is one frame's
        Util::Array<Util::Array<Input::InputEvent>> input;
    };

    /// checks the token and queues the request for Update()
    void HandleRequest(const Ptr<Http::HttpRequest>& request) override;

    /// start the job, returns true if it is already done
    bool Start(Job& job, Util::String& error);
    /// run a frame of the job, returns true when it is done
    bool Continue(Job& job, Util::String& error);
    /// turn a request for input into events
    void BuildInput(Job& job, Util::String& error) const;
    /// write the answer and let the server send it
    void Answer(const Job& job, const Util::String& error);

    Shell* core;
    Util::String token;
    ScreenshotCapture screenshotCapture;
    Util::Array<Job> jobs;
    bool started;
    Timing::Timer timer;
};

} // namespace Editor
