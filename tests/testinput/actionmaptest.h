#pragma once
//------------------------------------------------------------------------------
/**
    @class Test::ActionMapTest

    Tests the action map: the lookups, the per-frame edges, the player to device mapping, the deadzone,
    and the file going over the defaults.

    (C) 2026 Individual contributors, see AUTHORS file
*/
#include "testbase/testcase.h"

//------------------------------------------------------------------------------
namespace Test
{
class ActionMapTest : public TestCase
{
    __DeclareClass(ActionMapTest);
public:
    /// run the test
    virtual void Run();
};

} // namespace Test
//------------------------------------------------------------------------------
