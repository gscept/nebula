#pragma once
//------------------------------------------------------------------------------
/**
    @class RmlUi::RmlUiSystemInterface

    Time, logging, clipboard and path handling for RmlUi

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include <RmlUi/Core/SystemInterface.h>
#include "util/string.h"

namespace RmlUi
{

class RmlUiSystemInterface : public Rml::SystemInterface
{
public:
    ///
    double GetElapsedTime() override;
    ///
    bool LogMessage(Rml::Log::Type type, const Rml::String& message) override;
    ///
    void JoinPath(Rml::String& translatedPath, const Rml::String& documentPath, const Rml::String& path) override;
    ///
    void SetClipboardText(const Rml::String& text) override;
    ///
    void GetClipboardText(Rml::String& text) override;

private:
    /// no OS clipboard in nebula yet, keep it in process
    Util::String clipboard;
};

} // namespace RmlUi
