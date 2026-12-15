//------------------------------------------------------------------------------
//  @file cvarpagehandler.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "core/debug/cvarpagehandler.h"
#include "core/cvar.h"
#include "http/html/htmlpagewriter.h"
#include "util/dictionary.h"

namespace Debug
{
__ImplementClass(Debug::CVarPageHandler, 'CVPH', Http::HttpRequestHandler);

using namespace Http;
using namespace Util;
using namespace Core;

//------------------------------------------------------------------------------
/**
*/
CVarPageHandler::CVarPageHandler()
{
    this->SetName("CVars");
    this->SetDesc("show all console variables and their current values");
    this->SetRootLocation("cvar");
}

//------------------------------------------------------------------------------
/**
    A cvar's value is read through the accessor matching its type, which is what
    decides how the number is stored and how the text is formatted.
*/
String
CVarPageHandler::CVarValueAsString(Core::CVar* cVar)
{
    switch (CVarGetType(cVar))
    {
    case CVar_Int:
        return String::Sprintf("%d", CVarReadInt(cVar));
    case CVar_Float:
        return String::Sprintf("%g", CVarReadFloat(cVar));
    case CVar_String:
        {
            const char* value = CVarReadString(cVar);
            return (value != nullptr) ? String(value) : String("(not set)");
        }
    }
    return String("(unknown type)");
}

//------------------------------------------------------------------------------
/**
*/
void
CVarPageHandler::HandleRequest(const Ptr<HttpRequest>& request)
{
    n_assert(HttpMethod::Get == request->GetMethod());

    Ptr<HtmlPageWriter> htmlWriter = HtmlPageWriter::Create();
    htmlWriter->SetStream(request->GetResponseContentStream());
    htmlWriter->SetTitle("Nebula CVar System");
    if (!htmlWriter->Open())
    {
        request->SetStatus(HttpStatus::InternalServerError);
        return;
    }

    htmlWriter->Element(HtmlElement::Heading1, "CVar System");
    htmlWriter->AddAttr("href", "/index.html");
    htmlWriter->Element(HtmlElement::Anchor, "Home");
    htmlWriter->LineBreak();
    htmlWriter->Text(
        "Console variables. A cvar is created by the subsystem that reads it, "
        "written by the console or by code, and can be changed while the application runs. "
        "The values shown here were read at the start of the current frame.");

    // Put every cvar into a bucket named after the prefix in front of the first
    // underscore, which is the naming convention cvar names follow (r_, cl_, ed_, sv_, ui_).
    // CVar is an opaque struct outside of cvar.cc, so the pool is walked with CVarNext()
    // instead of normal pointer arithmetic.
    Dictionary<String, Array<Core::CVar*>> groupedCVars;
    IndexT numModified = 0;
    for (Core::CVar* it = CVarsBegin(); it != CVarsEnd(); it = CVarNext(it))
    {
        String name = CVarGetName(it);
        String group = "ungrouped";
        IndexT underscore = name.FindCharIndex('_');
        if (underscore != InvalidIndex && underscore > 0)
        {
            group = name.ExtractRange(0, underscore);
        }
        if (!groupedCVars.Contains(group))
        {
            groupedCVars.Add(group, Array<Core::CVar*>());
        }
        groupedCVars.ValueAtIndex(groupedCVars.FindIndex(group)).Append(it);
        if (CVarModified(it))
        {
            ++numModified;
        }
    }

    htmlWriter->LineBreak();
    htmlWriter->Text(String::Sprintf("Total CVars: %d, modified since created: %d", CVarNum(), numModified));

    // The dictionary keeps its keys sorted, so the groups appear in alphabetical order.
    for (IndexT grp = 0; grp < groupedCVars.Size(); ++grp)
    {
        const String& groupName = groupedCVars.KeyAtIndex(grp);
        Array<Core::CVar*>& cVars = groupedCVars.ValueAtIndex(grp);

        htmlWriter->Element(HtmlElement::Heading3, String::Sprintf("CVars: %s_ (%d)", groupName.AsCharPtr(), cVars.Size()));

        // Sort the cvars inside the group by name using a name-keyed dictionary.
        Dictionary<String, Core::CVar*> sortedCVars;
        sortedCVars.BeginBulkAdd();
        for (IndexT i = 0; i < cVars.Size(); ++i)
        {
            sortedCVars.Add(CVarGetName(cVars[i]), cVars[i]);
        }
        sortedCVars.EndBulkAdd();
        Array<Core::CVar*> sorted = sortedCVars.ValuesAsArray();

        htmlWriter->AddAttr("border", "1");
        htmlWriter->Begin(HtmlElement::Table);
        htmlWriter->AddAttr("bgcolor", "lightsteelblue");
        htmlWriter->Begin(HtmlElement::TableRow);
        htmlWriter->Element(HtmlElement::TableHeader, "Name");
        htmlWriter->Element(HtmlElement::TableHeader, "Type");
        htmlWriter->Element(HtmlElement::TableHeader, "Value");
        htmlWriter->Element(HtmlElement::TableHeader, "Modified");
        htmlWriter->Element(HtmlElement::TableHeader, "Description");
        htmlWriter->End(HtmlElement::TableRow);

        const char* typeNames[] = { "int", "float", "string" };
        for (IndexT i = 0; i < sorted.Size(); ++i)
        {
            Core::CVar* cVar = sorted[i];
            htmlWriter->Begin(HtmlElement::TableRow);
            htmlWriter->Element(HtmlElement::TableData, CVarGetName(cVar));
            htmlWriter->Element(HtmlElement::TableData, typeNames[CVarGetType(cVar)]);
            htmlWriter->Element(HtmlElement::TableData, this->CVarValueAsString(cVar));
            htmlWriter->Element(HtmlElement::TableData, CVarModified(cVar) ? "yes" : "");
            const char* desc = CVarGetDescription(cVar);
            htmlWriter->Element(HtmlElement::TableData, (desc != nullptr) ? desc : "");
            htmlWriter->End(HtmlElement::TableRow);
        }
        htmlWriter->End(HtmlElement::Table);
    }

    htmlWriter->Close();
    request->SetStatus(HttpStatus::OK);
}

} // namespace Debug
