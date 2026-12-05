//------------------------------------------------------------------------------
//  @file jsonbitfieldtest.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "jsonbitfieldtest.h"
#include "io/jsonreader.h"
#include "io/jsonwriter.h"
#include "io/memorystream.h"
#include "util/bitfield.h"
#include "math/point.h"
#include "math/vector.h"

namespace Test
{
__ImplementClass(Test::JsonBitFieldTest, 'JBFT', Test::TestCase);

using namespace IO;
using namespace Util;

//------------------------------------------------------------------------------
/**
*/
void
JsonBitFieldTest::Run()
{
    // A bitfield with no bits set is written as an empty list. The reader has to take that, and it has to
    // stay on the node it was given, so the attributes after it are read from the right place
    Ptr<MemoryStream> stream = MemoryStream::Create();
    Ptr<JsonWriter> writer = JsonWriter::Create();
    writer->SetStream(stream);
    VERIFY(writer->Open());
    writer->BeginObject("component");
    writer->Add(Util::BitField<16>(), "axisLock");
    writer->Add(7, "after");
    writer->End();
    writer->Close();

    stream->SetAccessMode(Stream::ReadAccess);
    stream->Open();
    Ptr<JsonReader> reader = JsonReader::Create();
    reader->SetStream(stream);
    VERIFY(reader->Open());
    VERIFY(reader->SetToNode("/component"));

    Util::BitField<16> bits;
    reader->Get<16>(bits, "axisLock");
    VERIFY(bits.IsNull());
    VERIFY(reader->GetInt("after") == 7);

    // A field the file wrote as something other than a list is a shape the reader cannot fix. It warns and
    // answers with an empty field, and the run continues
    Ptr<MemoryStream> wrongStream = MemoryStream::Create();
    Ptr<JsonWriter> wrongWriter = JsonWriter::Create();
    wrongWriter->SetStream(wrongStream);
    VERIFY(wrongWriter->Open());
    wrongWriter->BeginObject("component");
    wrongWriter->Add(0, "axisLock");
    wrongWriter->Add(7, "after");
    wrongWriter->End();
    wrongWriter->Close();

    wrongStream->SetAccessMode(Stream::ReadAccess);
    wrongStream->Open();
    Ptr<JsonReader> wrongReader = JsonReader::Create();
    wrongReader->SetStream(wrongStream);
    VERIFY(wrongReader->Open());
    VERIFY(wrongReader->SetToNode("/component"));

    Util::BitField<16> wrongBits;
    wrongReader->Get<16>(wrongBits, "axisLock");
    VERIFY(wrongBits.IsNull());
    VERIFY(wrongReader->GetInt("after") == 7);

    // A node with only values cannot be descended into. A failed descent has to leave the parent stack
    // alone, because the caller is still walking the node it was given
    Ptr<MemoryStream> stackStream = MemoryStream::Create();
    Ptr<JsonWriter> stackWriter = JsonWriter::Create();
    stackWriter->SetStream(stackStream);
    VERIFY(stackWriter->Open());
    stackWriter->BeginObject("components");
    stackWriter->Add(1, "scalar");
    stackWriter->End();
    stackWriter->Close();

    stackStream->SetAccessMode(Stream::ReadAccess);
    stackStream->Open();
    Ptr<JsonReader> stackReader = JsonReader::Create();
    stackReader->SetStream(stackStream);
    VERIFY(stackReader->Open());
    VERIFY(stackReader->SetToNode("/components"));
    VERIFY(!stackReader->SetToNode("scalar"));
    VERIFY(stackReader->HasAttr("scalar"));
    VERIFY(stackReader->GetInt("scalar") == 1);
    VERIFY(stackReader->SetToParent());

    // A math struct the managed side passes by value has to be classified the same way on both sides. A
    // type with a user-provided copy constructor is passed as a pointer instead, which puts the arguments
    // after it in the wrong registers
    VERIFY(std::is_trivially_copyable<Math::point>());
    VERIFY(std::is_trivially_copyable<Math::vector>());
    VERIFY(std::is_trivially_copyable<Math::vec3>());
    VERIFY(std::is_trivially_copyable<Math::quat>());

    reader->Close();
    stream->Close();
    wrongReader->Close();
    wrongStream->Close();
    stackReader->Close();
    stackStream->Close();
}

} // namespace Test
//------------------------------------------------------------------------------
