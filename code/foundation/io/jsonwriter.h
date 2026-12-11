#pragma once
//------------------------------------------------------------------------------
/**
    @class IO::JsonWriter
  
    Write Json-formatted data to a stream.
        
    @copyright
    (C) 2018-2020 Individual contributors, see AUTHORS file
*/    
#include "io/streamwriter.h"
#include "math/bezier.h"
#include "util/string.h"
#include "util/stack.h"
#include "util/bitfield.h"
#include "util/stringatom.h"
#include "util/variant.h"
#include "util/blob.h"
#include "util/bitfield.h"
#include <array>

namespace pjson
{
    class value_variant;
    class document;
}

//------------------------------------------------------------------------------
namespace IO
{
class JsonWriter : public IO::StreamWriter
{
    __DeclareClass(JsonWriter);
public:
    /// constructor
    JsonWriter();
    /// destructor
    virtual ~JsonWriter();
    /// begin writing the stream
    virtual bool Open();
    /// end writing the stream
    virtual void Close();

    /// begin a new array node 
    void BeginArray(const char * nodeName = nullptr);    

    /// begin a new node that can host key-value pairs
    void BeginObject(const char * nodeName = nullptr);
    /// end current object or array
    void End();
    
    /// add a value to the current array node
    template <typename T> void Add(const T & value, const Util::String & name = "");
    /// add a json subtree that was built elsewhere and is only known as text. This is what lets a
    /// feature contribute a node the writer has no type knowledge of
    void AddRaw(const char* jsonText, const Util::String & name = "");
    /// add std::array values to the current node
    template <typename T, size_t N> void Add(std::array<T, N> const& values, const Util::String& name = "");
    /// add a bezier curve, as the list of its control points
    template <typename VALUE, int NUM_CONTROL_POINTS> void Add(Math::BezierCurve<VALUE, NUM_CONTROL_POINTS> const& value, const Util::String& name = "");
	/// add bitfield of N size
	template<unsigned int N> void Add(Util::BitField<N> const& value, const Util::String& name = "");
    /// special handling for const strings
    void Add(const char * value, const Util::String & name = "");
    /// add a value to current object node
//    template <typename T> void Add(const Util::String & name, const T & value);

    /*
    ///
    void AddString(const Util::String & value);
    ///
    void AddBool(bool value);
    ///
    void AddInt(int value);
    ///
    void AddFloat(float value);
    ///
    void AddFloat2(const Math::vec2 & value);
    ///
    void AddVec4(const Math::vec4 & value);
    ///
    void AddMatrix44(const Math::mat4 & value);
    ///
    void AddTransform44(const Math::transform44 & value);

    /// set string attribute on current node
    void SetString(const Util::String& name, const Util::String& value);
    /// set bool attribute on current node
    void SetBool(const Util::String& name, bool value);
    /// set int attribute on current node
    void SetInt(const Util::String& name, int value);
    /// set float attribute on current node
    void SetFloat(const Util::String& name, float value);      
    /// set vec2 attribute on current node
    void SetVec2(const Util::String& name, const Math::vec2& value);
    /// set vec4 attribute on current node
    void SetVec4(const Util::String& name, const Math::vec4& value);
    /// set mat4 attribute on current node
    void SetMat4(const Util::String& name, const Math::mat4& value);
    /// set transform44 attribute on current node
    void SetTransform44(const Util::String& name, const Math::transform44& value);    
    /// generic setter, template specializations implemented in nebula3/code/addons/nebula2
    template<typename T> void Set(const Util::String& name, const T &value);
    */

private:

    pjson::document * document;    
    Util::Stack<pjson::value_variant*> hierarchy;
    Util::Stack<Util::String> nameHierarchy;
};

template<> void JsonWriter::Add(const Util::String& value, const Util::String& name);
template<> void JsonWriter::Add(const Util::StringAtom& value, const Util::String& name);
template<> void JsonWriter::Add(const Util::FourCC& value, const Util::String& name);
template<> void JsonWriter::Add(const bool& value, const Util::String& name);
template<> void JsonWriter::Add(const char& value, const Util::String& name);
template<> void JsonWriter::Add(const int8_t& value, const Util::String& name);
template<> void JsonWriter::Add(const uint8_t& value, const Util::String& name);
template<> void JsonWriter::Add(const int& value, const Util::String& name);
template<> void JsonWriter::Add(const unsigned int& value, const Util::String& name);
template<> void JsonWriter::Add(const uint64_t& value, const Util::String& name);
template<> void JsonWriter::Add(const int16_t& value, const Util::String& name);
template<> void JsonWriter::Add(const uint16_t& value, const Util::String& name);
template<> void JsonWriter::Add(const float& value, const Util::String& name);
template<> void JsonWriter::Add(const double& value, const Util::String& name);
template<> void JsonWriter::Add(const Math::vec3& value, const Util::String& name);
template<> void JsonWriter::Add(const Math::vec4& value, const Util::String& name);
template<> void JsonWriter::Add(const Math::vec2& value, const Util::String& name);
template<> void JsonWriter::Add(const Math::mat4& value, const Util::String& name);
template<> void JsonWriter::Add(const Math::transform44& value, const Util::String& name);
template<> void JsonWriter::Add(const Util::Variant& value, const Util::String& name);
template<> void JsonWriter::Add(const Util::Guid& value, const Util::String& name);
template<> void JsonWriter::Add(const Util::Array<int>& value, const Util::String& name);
template<> void JsonWriter::Add(const Util::Array<Util::String>& value, const Util::String& name);

//------------------------------------------------------------------------------
/**
*/
template<typename T, size_t N>
inline void
JsonWriter::Add(std::array<T, N> const& values, const Util::String& name)
{
    this->BeginArray(name.AsCharPtr());
    for (T const& value : values)
    {
        this->Add<T>(value);
    }
    this->End();
}

//------------------------------------------------------------------------------
/**
    The curve becomes an array with one entry per control point.
*/
template<typename VALUE, int NUM_CONTROL_POINTS>
inline void
JsonWriter::Add(Math::BezierCurve<VALUE, NUM_CONTROL_POINTS> const& value, const Util::String& name)
{
    this->BeginArray(name.AsCharPtr());
    for (IndexT i = 0; i < NUM_CONTROL_POINTS; i++)
    {
        this->Add<VALUE>(value.GetPoint(i));
    }
    this->End();
}

//------------------------------------------------------------------------------
/**
*/
template<unsigned int N>
inline void
JsonWriter::Add(Util::BitField<N> const& value, const Util::String& name)
{
	Util::Array<int> tempArr;
	for (uint i = 0; i < N; i++)
	{
		if (value.IsSet(i))
		{
			tempArr.Append(i);
		}
	}
	this->Add(tempArr, name);
}


} // namespace IO
//------------------------------------------------------------------------------
