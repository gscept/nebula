#pragma once
//------------------------------------------------------------------------------
/**
    @class Test::CurveTest

    Tests Curves::Curve and the file format a curve is saved in.

    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "testbase/testcase.h"

namespace Test
{
class CurveTest : public TestCase
{
    __DeclareClass(CurveTest);
public:
    /// run the test
    virtual void Run();
};

} // namespace Test
