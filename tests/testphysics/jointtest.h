#pragma once
//------------------------------------------------------------------------------
/**
    @class Test::JointTest

    Tests the joint context against a physics scene: what each joint type allows, the hinge drive,
    breaking, and the joints going away with their actors.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
#include "testbase/testcase.h"

//------------------------------------------------------------------------------
namespace Test
{
class JointTest : public TestCase
{
    __DeclareClass(JointTest);
public:
    /// run the test
    virtual void Run();
};

} // namespace Test
//------------------------------------------------------------------------------
