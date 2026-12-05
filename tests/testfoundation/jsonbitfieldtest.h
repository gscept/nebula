#pragma once
//------------------------------------------------------------------------------
/**
    @class Test::JsonBitFieldTest

    Reads the shapes a level file can carry for a bitfield, and the node the reader is left on after it.

    (C) 2026 Individual contributors, see AUTHORS file
*/
#include "testbase/testcase.h"

//------------------------------------------------------------------------------
namespace Test
{
class JsonBitFieldTest : public TestCase
{
    __DeclareClass(JsonBitFieldTest);
public:
    /// run the test
    virtual void Run();
};

} // namespace Test
//------------------------------------------------------------------------------
