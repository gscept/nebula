#pragma once
//------------------------------------------------------------------------------
/**
    @class RmlUi::RmlUiInputHandler

    Forwards nebula input events to the RmlUi context

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "input/inputhandler.h"

namespace RmlUi
{

class RmlUiInputHandler : public Input::InputHandler
{
    __DeclareClass(RmlUiInputHandler);
public:
    /// constructor
    RmlUiInputHandler();
    /// destructor
    virtual ~RmlUiInputHandler();

protected:
    /// called when an input event should be processed
    bool OnEvent(const Input::InputEvent& inputEvent) override;
};

} // namespace RmlUi
