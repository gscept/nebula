//------------------------------------------------------------------------------
//  rmluiinputhandler.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "render/stdneb.h"
#include "rmluiinputhandler.h"
#include "rmluicontext.h"

namespace RmlUi
{
__ImplementClass(RmlUi::RmlUiInputHandler, 'RMIH', Input::InputHandler);

//------------------------------------------------------------------------------
/**
*/
RmlUiInputHandler::RmlUiInputHandler()
{
    // empty
}

//------------------------------------------------------------------------------
/**
*/
RmlUiInputHandler::~RmlUiInputHandler()
{
    // empty
}

//------------------------------------------------------------------------------
/**
*/
bool
RmlUiInputHandler::OnEvent(const Input::InputEvent& inputEvent)
{
    switch (inputEvent.GetType())
    {
    case Input::InputEvent::Reset:
        this->OnReset();
        return false;
    default:
        return RmlUiContext::ProcessInput(inputEvent);
    }
}

} // namespace RmlUi
