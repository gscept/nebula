//------------------------------------------------------------------------------
//  backend/rmluifileinterface.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "render/stdneb.h"
#include "rmluifileinterface.h"
#include "io/ioserver.h"
#include <cstdio>

namespace RmlUi
{

//------------------------------------------------------------------------------
/**
*/
Rml::FileHandle
RmlUiFileInterface::Open(const Rml::String& path)
{
    IO::URI uri(path.c_str());
    if (!IO::FileExists(uri))
    {
        return 0;
    }

    Ptr<IO::Stream> stream = IO::CreateStream(uri);
    stream->SetAccessMode(IO::Stream::ReadAccess);
    if (!stream->Open())
    {
        n_warning("RmlUi: failed to open '%s'\n", path.c_str());
        return 0;
    }

    const Rml::FileHandle handle = this->nextHandle++;
    this->openFiles.Add(handle, stream);
    return handle;
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiFileInterface::Close(Rml::FileHandle file)
{
    IndexT i = this->openFiles.FindIndex(file);
    n_assert(i != InvalidIndex);
    this->openFiles.ValueAtIndex(i)->Close();
    this->openFiles.EraseAtIndex(i);
}

//------------------------------------------------------------------------------
/**
*/
IO::Stream*
RmlUiFileInterface::Get(Rml::FileHandle file)
{
    IndexT i = this->openFiles.FindIndex(file);
    n_assert(i != InvalidIndex);
    return this->openFiles.ValueAtIndex(i).get();
}

//------------------------------------------------------------------------------
/**
*/
size_t
RmlUiFileInterface::Read(void* buffer, size_t size, Rml::FileHandle file)
{
    return (size_t)this->Get(file)->Read(buffer, (IO::Stream::Size)size);
}

//------------------------------------------------------------------------------
/**
*/
bool
RmlUiFileInterface::Seek(Rml::FileHandle file, long offset, int origin)
{
    IO::Stream::SeekOrigin seekOrigin = IO::Stream::Begin;
    if (origin == SEEK_CUR)
    {
        seekOrigin = IO::Stream::Current;
    }
    else if (origin == SEEK_END)
    {
        seekOrigin = IO::Stream::End;
    }
    this->Get(file)->Seek(offset, seekOrigin);
    return true;
}

//------------------------------------------------------------------------------
/**
*/
size_t
RmlUiFileInterface::Tell(Rml::FileHandle file)
{
    return (size_t)this->Get(file)->GetPosition();
}

//------------------------------------------------------------------------------
/**
*/
size_t
RmlUiFileInterface::Length(Rml::FileHandle file)
{
    return (size_t)this->Get(file)->GetSize();
}

} // namespace RmlUi
