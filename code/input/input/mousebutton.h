#pragma once
//------------------------------------------------------------------------------
/**
    @class Input::MouseButton
    
    Mouse button codes and conversion from/to string.
    
    @copyright
    (C) 2006 Radon Labs GmbH
    (C) 2013-2020 Individual contributors, see AUTHORS file
*/
#include "core/types.h"
#include "util/string.h"

//------------------------------------------------------------------------------
namespace Input
{
class MouseButton
{
public:
    /// code enums
    enum Code
    {
        LeftButton   = 0,
        RightButton  = 1,
        MiddleButton = 2,

        NumMouseButtons,
        InvalidMouseButton,
    };
    
    /// convert to string
    static Util::String ToString(Code code);
    /// convert from string
    static Code FromString(const Util::String& str);
    /// return true when a string is one of the buttons
    static bool IsValid(const Util::String& str);
};

} // namespace Input
//------------------------------------------------------------------------------

    