#pragma once
//------------------------------------------------------------------------------
/**
    @class Test::TriggerTest

    Tests trigger shapes and the overlap query against a physics scene.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
#include "testbase/testcase.h"

//------------------------------------------------------------------------------
namespace Test
{
class TriggerTest : public TestCase
{
    __DeclareClass(TriggerTest);
public:
    /// run the test
    virtual void Run();
};

} // namespace Test
//------------------------------------------------------------------------------
