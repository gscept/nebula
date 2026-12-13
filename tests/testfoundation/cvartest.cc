//------------------------------------------------------------------------------
//  cvartest.cc
// (C) 2018 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "stdneb.h"
#include "cvartest.h"
#include "core/cvar.h"

namespace Test
{
__ImplementClass(Test::CVarTest, 'CVTS' , Test::TestCase);

using namespace Core;

//------------------------------------------------------------------------------
/**
*/
void
CVarTest::Run()
{
    n_printf("Note: this test will warn about incorrect type reading - this is intended.\n");
    CVarCreateInfo intInfo;
    intInfo.name = "testInt";
    intInfo.defaultValue = "10";
    intInfo.type = CVar_Int;
    CVar* testInt = CVarCreate(intInfo);
    VERIFY(10 == CVarReadInt(testInt));
    VERIFY(0 == CVarReadFloat(testInt));
    VERIFY(0 == CVarReadString(testInt));

    CVarCreateInfo floatInfo;
    floatInfo.name = "testFloat";
    floatInfo.defaultValue = "2.5";
    floatInfo.type = CVar_Float;
    CVar* testFloat = CVarCreate(floatInfo);
    VERIFY(2.5f == CVarReadFloat(testFloat));
    VERIFY(0 == CVarReadInt(testFloat));
    VERIFY(0 == CVarReadString(testFloat));

    CVarCreateInfo stringInfo;
    stringInfo.name = "testString";
    stringInfo.defaultValue = "gnyrf";
    stringInfo.type = CVar_String;
    CVar* testString = CVarCreate(stringInfo);
    VERIFY(0 == Util::String::StrCmp("gnyrf", CVarReadString(testString)));
    VERIFY(0 == CVarReadInt(testString));
    VERIFY(0 == CVarReadFloat(testString));

    CVar* intVar = CVarGet("testInt");
    VERIFY(intVar == testInt);
    CVar* floatVar = CVarGet("testFloat");
    VERIFY(floatVar == testFloat);
    CVar* strVar = CVarGet("testString");
    VERIFY(strVar == testString);

    CVarWriteInt(intVar, 5);
    VERIFY(5 == CVarReadInt(intVar));
    VERIFY(5 == CVarReadInt(testInt));

    CVarWriteFloat(floatVar, 5);
    VERIFY(5.0f == CVarReadFloat(floatVar));
    
    const char* newStr = "Testing, testing... Everything seems to be in order.";
    CVarWriteString(strVar, newStr);
    VERIFY(0 == Util::String::StrCmp(newStr, CVarReadString(strVar)));

    // Re-declaring an existing cvar with another type must carry the value across. Writing only
    // the type tag left the old value to be read as the wrong kind, a float's bits handed back
    // as a string pointer, which crashes whoever reads it.
    CVarCreateInfo asFloat;
    asFloat.name = "testRedeclare";
    asFloat.defaultValue = "1.5";
    asFloat.type = CVar_Float;
    CVar* redeclared = CVarCreate(asFloat);
    VERIFY(1.5f == CVarReadFloat(redeclared));

    CVarCreateInfo asInt;
    asInt.name = "testRedeclare";
    asInt.defaultValue = "0";
    asInt.type = CVar_Int;
    redeclared = CVarCreate(asInt);
    VERIFY(1 == CVarReadInt(redeclared)); // 1.5 carried across and parsed as int

    CVarCreateInfo againSameType;
    againSameType.name = "testRedeclare";
    againSameType.defaultValue = "7";
    againSameType.type = CVar_Int;
    redeclared = CVarCreate(againSameType);
    VERIFY(1 == CVarReadInt(redeclared)); // same type re-declaration keeps the value set

    CVarCreateInfo asString;
    asString.name = "testRedeclare";
    asString.defaultValue = "";
    asString.type = CVar_String;
    redeclared = CVarCreate(asString);
    VERIFY(0 == Util::String::StrCmp("1", CVarReadString(redeclared))); // the number, as text

    CVarWriteString(redeclared, "stored");
    CVarCreateInfo backToFloat;
    backToFloat.name = "testRedeclare";
    backToFloat.defaultValue = "0";
    backToFloat.type = CVar_Float;
    redeclared = CVarCreate(backToFloat);
    VERIFY(0.0f == CVarReadFloat(redeclared)); // unparseable text falls back to 0, and the old string is gone, not leaked or freed as a number
}

}; 