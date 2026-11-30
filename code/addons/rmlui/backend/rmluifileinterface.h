#pragma once
//------------------------------------------------------------------------------
/**
    @class RmlUi::RmlUiFileInterface

    Routes RmlUi file access through the nebula IoServer, so assigns and
    archives work in documents, style sheets and fonts

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include <RmlUi/Core/FileInterface.h>
#include "io/stream.h"
#include "util/dictionary.h"

namespace RmlUi
{

class RmlUiFileInterface : public Rml::FileInterface
{
public:
    ///
    Rml::FileHandle Open(const Rml::String& path) override;
    ///
    void Close(Rml::FileHandle file) override;
    ///
    size_t Read(void* buffer, size_t size, Rml::FileHandle file) override;
    ///
    bool Seek(Rml::FileHandle file, long offset, int origin) override;
    ///
    size_t Tell(Rml::FileHandle file) override;
    ///
    size_t Length(Rml::FileHandle file) override;

private:
    ///
    IO::Stream* Get(Rml::FileHandle file);

    Util::Dictionary<Rml::FileHandle, Ptr<IO::Stream>> openFiles;
    Rml::FileHandle nextHandle = 1;
};

} // namespace RmlUi
