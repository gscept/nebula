#pragma once
//------------------------------------------------------------------------------
/**
    @class IO::JsonReader
  
    Reads json formatted data with random access from a stream using 
    pjson as backend. The json document is represented as a tree of
    nodes, which can be navigated and queried.
        
    @copyright
    (C) 2018-2020 Individual contributors, see AUTHORS file
*/
#include "io/streamreader.h"
#include "math/vec4.h"
#include "math/vec2.h"
#include "math/mat4.h"
#include "math/bezier.h"
#include "util/stack.h"
#include "util/array.h"
#include "util/stringatom.h"
#include "util/bitfield.h"
#include "util/variant.h"
#include "pjson/pjson.h"
#include <array>

namespace pjson
{
    class value_variant;
    class document;
}
//------------------------------------------------------------------------------
namespace IO
{
class JsonReader : public StreamReader
{
    __DeclareClass(JsonReader);
public:
    /// constructor
    JsonReader();
    /// destructor
    virtual ~JsonReader();

    /// begin reading from the stream
    virtual bool Open();
    /// end reading from the stream
    virtual void Close();

    /// return true if node exists 
    bool HasNode(const Util::String& path);
            
    /// sets the current node to root
    void SetToRoot();
    /// set current node as path, accepts / as separator and [number] to access array/object elements
    bool SetToNode(const Util::String& path);        
    
    /// set current node to first child, false if none exists
    bool SetToFirstChild(const Util::String& name = "");
    /// set to next child, false if none exists
    bool SetToNextChild();
    /// set current node to parent, return false if no parent exists
    bool SetToParent();
    
    /// gets the childname of the child at index, or empty string if no child exists or has no name.
    Util::String GetChildNodeName(SizeT childIndex);

    /// check if current node is a string
    bool IsString() const;
    /// check if current node is an array
    bool IsArray() const;    
    /// check if current node is an object (can have keys)
    bool IsObject() const;
    /// check if current node has children (json object or array)
    bool HasChildren() const;    
    /// children count
    SizeT CurrentSize() const;
    /// return true if matching attribute exists on current node
    bool HasAttr(const char* attr) const;
    /// return names of all attrs on current node
    Util::Array<Util::String> GetAttrs() const;

    /// get name of current node
    Util::String GetCurrentNodeName() const;

    /// the current node as json text. This is what lets a feature read a node the reader has no
    /// type knowledge of
    Util::String GetRawJson() const;

    /// get string attribute value from current node
    Util::String GetString(const char* attr =  0) const;
    /// get stringatom attribute value from current node
    Util::StringAtom GetStringAtom(const char* attr = 0) const;
    /// get bool attribute value from current node
    bool GetBool(const char* attr = 0) const;
    /// get int attribute value from current node
    int GetInt(const char* attr = 0) const;
    /// get unsigned int attribute value from current node
    uint GetUInt(const char* attr = 0) const;
    /// get float attribute value from current node
    float GetFloat(const char* attr = 0) const;
    /// get vec2 attribute value from current node
    Math::vec2 GetVec2(const char* attr = 0) const;
    /// get vec4 attribute value from current node
    Math::vec3 GetVec3(const char* attr = 0) const;
    /// get vec4 attribute value from current node
    Math::vec4 GetVec4(const char* attr = 0) const;
    /// get mat4 attribute value from current node
    Math::mat4 GetMat4(const char* attr = 0) const;
    /// get transform44 attribute value from current node
    Math::transform44 GetTransform44(const char* attr = 0) const;
    /// generic getter for extension types
    template<typename T> void Get(T& target, const char* attr = 0);
    /// getter for std::array
    template<typename T, size_t N> void Get(std::array<T, N>& target, const char* attr = 0);
    /// getter for a bezier curve, which is written as the list of its control points
    template<typename VALUE, int NUM_CONTROL_POINTS> void Get(Math::BezierCurve<VALUE, NUM_CONTROL_POINTS>& target, const char* attr = 0);
    /// getter for bitfield of N size
    template<unsigned int N> void Get(Util::BitField<N>& target, const char* attr = 0);
    
    /// get optional string attribute value from current node
    Util::String GetOptString(const char* attr, const Util::String& defaultValue) const;
    /// get optional bool attribute value from current node
    bool GetOptBool(const char* attr, bool defaultValue) const;
    /// get optional int attribute value from current node
    int GetOptInt(const char* attr, int defaultValue) const;
    /// get optional float attribute value from current node
    float GetOptFloat(const char* attr, float defaultValue) const;    
    /// get vec2 attribute value from current node
    Math::vec2 GetOptVec2(const char* attr, const Math::vec2& defaultValue) const;
    /// get optional vec4 attribute value from current node
    Math::vec4 GetOptVec4(const char* attr, const Math::vec4& defaultValue) const;
    /// get optional mat4 attribute value from current node
    Math::mat4 GetOptMat4(const char* attr, const Math::mat4& defaultValue) const;
    /// get transform44 attribute value from current node
    Math::transform44 GetOptTransform44(const char* attr, const Math::transform44& defaultValue) const;

    /// generic getter for optional items
    template<typename T> bool GetOpt(T& target, const char* attr = 0);
    /// generic getter for optional items
    template<typename T> bool GetOpt(T& target, const char* attr, const T& _default);

private:  
    ///
    const pjson::value_variant* GetChild(const char * key = 0) const;
       
    pjson::document* document;
    const pjson::value_variant* curNode;
    IndexT childIdx = -1;
    Util::Stack<const pjson::value_variant*> parents;
    Util::Stack<IndexT> parentIdx;
    // 0 terminated buffer containing the raw json file
    char * buffer = nullptr;
    // the size of that buffer, which is the upper bound for re-serializing any node in it
    SizeT bufferSize = 0;
};

template<> void JsonReader::Get<bool>(bool& ret, const char* attr);
template<> void JsonReader::Get<Util::Array<uint32_t>>(Util::Array<uint32_t>& ret, const char* attr);
template<> void JsonReader::Get<Util::Array<int>>(Util::Array<int>& ret, const char* attr);
template<> void JsonReader::Get<int64_t>(int64_t& ret, const char* attr);
template<> void JsonReader::Get<int32_t>(int32_t& ret, const char* attr);
template<> void JsonReader::Get<int16_t>(int16_t& ret, const char* attr);
template<> void JsonReader::Get<int8_t>(int8_t& ret, const char* attr);
template<> void JsonReader::Get<char>(char& ret, const char* attr);
template<> void JsonReader::Get<Math::mat4>(Math::mat4& ret, const char* attr);
template<> void JsonReader::Get<Math::int2>(Math::int2& ret, const char* attr);
template<> void JsonReader::Get<Math::vector>(Math::vector& ret, const char* attr);
template<> void JsonReader::Get<Math::vec4>(Math::vec4& ret, const char* attr);
template<> void JsonReader::Get<Math::vec3>(Math::vec3& ret, const char* attr);
template<> void JsonReader::Get<Math::vec2>(Math::vec2& ret, const char* attr);
template<> void JsonReader::Get<uint32_t>(uint32_t& ret, const char* attr);
template<> void JsonReader::Get<uint64_t>(uint64_t& ret, const char* attr);
template<> void JsonReader::Get<uint16_t>(uint16_t& ret, const char* attr);
template<> void JsonReader::Get<uint8_t>(uint8_t& ret, const char* attr);
template<> void JsonReader::Get<float>(float& ret, const char* attr);
template<> void JsonReader::Get<double>(double& ret, const char* attr);
template<> void JsonReader::Get<Util::Variant>(Util::Variant& ret, const char* attr);
template<> void JsonReader::Get<Util::String>(Util::String& ret, const char* attr);
template<> void JsonReader::Get<Util::FourCC>(Util::FourCC& ret, const char* attr);
template<> void JsonReader::Get<Util::StringAtom>(Util::StringAtom& ret, const char* attr);
template<> void JsonReader::Get<Util::Array<float>>(Util::Array<float>& ret, const char* attr);
template<> void JsonReader::Get<Util::Array<Util::String>>(Util::Array<Util::String>& ret, const char* attr);
template<> bool JsonReader::GetOpt<bool>(bool& ret, const char* attr);
template<> bool JsonReader::GetOpt<int>(int& ret, const char* attr);
template<> bool JsonReader::GetOpt<uint16_t>(uint16_t& ret, const char* attr);
template<> bool JsonReader::GetOpt<uint32_t>(uint32_t& ret, const char* attr);
template<> bool JsonReader::GetOpt<float>(float& ret, const char* attr);
template<> bool JsonReader::GetOpt<double>(double& ret, const char* attr);
template<> bool JsonReader::GetOpt<Math::vec4>(Math::vec4& ret, const char* attr);
template<> bool JsonReader::GetOpt<Math::quat>(Math::quat& ret, const char* attr);
template<> bool JsonReader::GetOpt<Math::mat4>(Math::mat4& ret, const char* attr);
template<> bool JsonReader::GetOpt<Util::String>(Util::String& ret, const char* attr);
template<> bool JsonReader::GetOpt<Util::Array<int>>(Util::Array<int>& target, const char* attr);
template<> bool JsonReader::GetOpt<Util::Array<uint32_t>>(Util::Array<uint32_t>& target, const char* attr);
template<> bool JsonReader::GetOpt<Util::Array<float>>(Util::Array<float>& target, const char* attr);
template<> bool JsonReader::GetOpt<Util::Array<Util::String>>(Util::Array<Util::String>& target, const char* attr);

//------------------------------------------------------------------------------
/**
*/
template<typename T>
inline bool
JsonReader::GetOpt(T& target, const char* attr)
{
    if (this->HasAttr(attr))
    {
        this->Get(target, attr);
        return true;
    }
    return false;
}

//------------------------------------------------------------------------------
/**
*/
template<typename T> 
inline bool
JsonReader::GetOpt(T& target, const char* attr, const T& defaultVal)
{
    if (!this->GetOpt<T>(target, attr))
    {
        target = defaultVal;
        return false;
    }
    return true;
}

//------------------------------------------------------------------------------
/**
*/
template<typename T, size_t N>
inline void
JsonReader::Get(std::array<T, N>& ret, const char* attr)
{
    const pjson::value_variant* node = this->GetChild(attr);

    n_assert(node->is_array());
    n_assert(node->size() == N);

    if constexpr (N > 0)
    {
        if (attr != nullptr)
        {
            this->SetToNode(attr);
        }

        // SetToFirstChild and SetToNextChild only walk children that are themselves objects
        // or arrays, and the entries of an array over numbers are neither. The cursor is
        // moved over the entries by index instead, keeping the same push and pop of the
        // current node the other Get methods expect
        this->parents.Push(this->curNode);
        this->parentIdx.Push(this->childIdx);
        for (size_t i = 0; i < N; i++)
        {
            this->curNode = &this->parents.Peek()->get_value_at_index((uint)i);
            this->childIdx = (IndexT)i;
            this->Get<T>(ret[i]);
        }
        this->curNode = this->parents.Pop();
        this->childIdx = this->parentIdx.Pop();

        if (attr != nullptr)
        {
            this->SetToParent();
        }
    }
}

//------------------------------------------------------------------------------
/**
    The curve is one array with one entry per control point, and each entry is the point itself: a
    number for a curve over numbers, an array of numbers for a curve over a path. A file that holds
    fewer points than the curve leaves the rest at zero, which is what lets a file written for a
    shorter curve be read by one with more points.
*/
template<typename VALUE, int NUM_CONTROL_POINTS>
inline void
JsonReader::Get(Math::BezierCurve<VALUE, NUM_CONTROL_POINTS>& ret, const char* attr)
{
    const pjson::value_variant* node = this->GetChild(attr);
    if (nullptr == node || !node->is_array())
    {
        return;
    }

    const SizeT num = (SizeT)node->size() < NUM_CONTROL_POINTS ? (SizeT)node->size() : NUM_CONTROL_POINTS;
    for (SizeT i = 0; i < num; i++)
    {
        const pjson::value_variant& at = node->get_value_at_index(i);
        VALUE point;
        if constexpr (Math::BezierNumComponents<VALUE>::value == 1)
        {
            point = at.as_float();
        }
        else
        {
            // the vector types load their numbers through a single aligned read, so the numbers are
            // gathered into a buffer that is aligned for that read
            alignas(16) float components[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
            for (int c = 0; c < Math::BezierNumComponents<VALUE>::value; c++)
            {
                components[c] = at.get_value_at_index(c).as_float();
            }
            point.load(components);
        }
        ret.SetPoint(IndexT(i), point);
    }
}

//------------------------------------------------------------------------------
/**
*/
template<unsigned int N>
inline void
JsonReader::Get(Util::BitField<N>& ret, const char* attr)
{
    // the field is a list of the bits which are set, read from the attribute, not the current node
    Util::Array<int> arr;
    this->Get<Util::Array<int>>(arr, attr);

    // the list replaces the value, a bit the list leaves out is clear even if the default sets it
    ret = Util::BitField<N>();
    unsigned int count = arr.Size();
    if (count > N)
    {
        n_warning("JsonReader: attribute '%s' lists %d bits, more than the field's %d\n", attr, count, N);
        count = N;
    }
    for (unsigned int i = 0; i < count; i++)
    {
        if (arr[i] < 0 || arr[i] >= (int)N)
        {
            n_warning("JsonReader: attribute '%s' lists bit %d, which is outside the field\n", attr, arr[i]);
            continue;
        }
        ret.SetBit(arr[i]);
    }
}

} // namespace IO
//------------------------------------------------------------------------------
