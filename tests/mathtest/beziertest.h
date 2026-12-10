#pragma once
//------------------------------------------------------------------------------
/**
    @class Test::BezierTest

    Tests Math::BezierCurve, which is a curve with a compile time number of control points.

    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "testbase/testcase.h"

namespace Test
{
class BezierTest : public TestCase
{
    __DeclareClass(BezierTest);
public:
    /// run the test
    virtual void Run();
};

} // namespace Test
