#pragma once
//------------------------------------------------------------------------------
/**
    @class Game::ComponentInspection
    
    Component inspection functions.

    Implements various inspection functions for different types of components
    
    @copyright
    (C) 2020 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "util/delegate.h"
#include "util/stringatom.h"
#include "util/string.h"
#include "util/array.h"
#include "game/entity.h"
#include "game/componentid.h"
#include "basegamefeature/components/position.h"
#include "basegamefeature/components/orientation.h"
#include "basegamefeature/components/scale.h"
#include "basegamefeature/components/velocity.h"
#include "util/bitfield.h"
#include "util/color.h"
#include "imgui.h"
#include "math/vec2.h"
#include "math/vec3.h"
#include "math/vec4.h"
#include "math/point.h"
#include "math/vector.h"
#include "math/bezier.h"
#include <array>
#include <type_traits>

namespace Game
{

class ComponentInspection
{
public:
    using DrawFunc = void(*)(Game::Entity, Game::ComponentId, void*, bool*);
    /// draws a field that holds a resource, with the field's name and the URN type it takes
    /// (nullptr for any), on the field data
    using ResourceDrawFunc = void(*)(Game::Entity, Game::ComponentId, const char* field, const char* resourceType, void*, bool*);
    
    static ComponentInspection* Instance();
    static void Destroy();

    template<typename COMPONENT_TYPE>
    static void Register(ComponentId component);

    static void DrawInspector(Game::Entity owner, ComponentId component, void* data, bool* commit);

    /// Turns the field values of a component into text, one line per field.
    using StringifyFunc = void(*)(Game::Entity, Game::ComponentId, const void*, Util::Array<Util::String>&);
    static void StringifyInspector(Game::Entity owner, ComponentId component, const void* data, Util::Array<Util::String>& out);

    /// Set a custom component inspector draw function
    static void OverrideInspector(ComponentId component, DrawFunc func);
    /// Set a custom draw function for one field of a component, it gets the field data instead of the component data
    static void OverrideField(ComponentId component, const Util::StringAtom& field, DrawFunc func);
    /// Get the custom draw function of a field, null if it has none
    static DrawFunc GetFieldOverride(ComponentId component, const char* field);
    /// Set how resource fields are drawn, the editor sets one that picks assets. Null draws them as text
    static void SetResourceFieldDrawer(ResourceDrawFunc func);
    /// Draw a field that holds a resource, a field of type resource or one that names a resourceType
    static void DrawResourceField(Game::Entity owner, ComponentId component, const char* field, const char* resourceType, void* data, bool* commit);
    /// True if a field gives a min, max or step, the bounds and step as the IDL traits hold them
    static bool HasRange(double min, double max, double step);
    /// Draw a number or vector field held to a range, each of its count components is of the ImGui data type
    static void DrawRangedField(ImGuiDataType type, int count, void* data, double min, double max, double step, bool* commit);
    /// True if a field of this type name and resource type holds a resource
    static bool IsResourceField(const char* fieldTypename, const char* resourceType);
    /// Draw a field that holds a bezier curve: a row of number boxes for every control point, and a
    /// drawing of the curve's first number over those points. The points lie one after another,
    /// strideFloats apart, and one point holds numComponents of them.
    static void DrawBezierField(void* points, int numComponents, int strideFloats, int numPoints, bool* commit);

    // set to true if you want full information to be displayed in the inspector
    bool debug = false;

private:
    ComponentInspection();
    ~ComponentInspection();

    static ComponentInspection* Singleton;

    Util::Array<DrawFunc> inspectors;
    Util::Array<StringifyFunc> stringifiers;

    struct FieldOverride
    {
        ComponentId component;
        Util::StringAtom field;
        DrawFunc func;
    };
    Util::Array<FieldOverride> fieldOverrides;
    ResourceDrawFunc resourceDrawer = nullptr;
};

//------------------------------------------------------------------------------
/**
*/
template<typename TYPE>
inline void
ComponentDrawFuncT(Game::Entity owner, ComponentId component, void* data, bool* commit);

//------------------------------------------------------------------------------
/**
    How a field type that can be held to a range is laid out for ImGui, a number of components
    of one data type. A type that cannot has a count of zero
*/
template<typename TYPE>
struct InspectorRangedType
{
    static constexpr ImGuiDataType type = ImGuiDataType_COUNT;
    static constexpr int count = 0;
};

template<typename TYPE>
    requires (std::is_arithmetic_v<TYPE> && !std::is_same_v<TYPE, bool>)
struct InspectorRangedType<TYPE>
{
    static constexpr ImGuiDataType Type()
    {
        if constexpr (std::is_same_v<TYPE, float>)
        {
            return ImGuiDataType_Float;
        }
        else if constexpr (std::is_same_v<TYPE, double>)
        {
            return ImGuiDataType_Double;
        }
        else if constexpr (sizeof(TYPE) == 1)
        {
            return std::is_signed_v<TYPE> ? ImGuiDataType_S8 : ImGuiDataType_U8;
        }
        else if constexpr (sizeof(TYPE) == 2)
        {
            return std::is_signed_v<TYPE> ? ImGuiDataType_S16 : ImGuiDataType_U16;
        }
        else if constexpr (sizeof(TYPE) == 4)
        {
            return std::is_signed_v<TYPE> ? ImGuiDataType_S32 : ImGuiDataType_U32;
        }
        else
        {
            return std::is_signed_v<TYPE> ? ImGuiDataType_S64 : ImGuiDataType_U64;
        }
    }
    static constexpr ImGuiDataType type = Type();
    static constexpr int count = 1;
};

template<> struct InspectorRangedType<Math::int2> { static constexpr ImGuiDataType type = ImGuiDataType_S32; static constexpr int count = 2; };
template<> struct InspectorRangedType<Math::vec2> { static constexpr ImGuiDataType type = ImGuiDataType_Float; static constexpr int count = 2; };
template<> struct InspectorRangedType<Math::vec3> { static constexpr ImGuiDataType type = ImGuiDataType_Float; static constexpr int count = 3; };
template<> struct InspectorRangedType<Math::point> { static constexpr ImGuiDataType type = ImGuiDataType_Float; static constexpr int count = 3; };
template<> struct InspectorRangedType<Math::vector> { static constexpr ImGuiDataType type = ImGuiDataType_Float; static constexpr int count = 3; };
template<> struct InspectorRangedType<Math::vec4> { static constexpr ImGuiDataType type = ImGuiDataType_Float; static constexpr int count = 4; };

template<typename VALUE, std::size_t NUM_VALUES>
    requires (std::is_arithmetic_v<VALUE> && !std::is_same_v<VALUE, bool>)
struct InspectorRangedType<std::array<VALUE, NUM_VALUES>>
{
    static constexpr ImGuiDataType type = InspectorRangedType<VALUE>::type;
    static constexpr int count = static_cast<int>(NUM_VALUES);
};

//------------------------------------------------------------------------------
/**
    A field that holds a bezier curve: how many directions one control point has, how many control
    points the curve is drawn with, and how many floats one control point takes up where it lies. A
    vec3 keeps a whole float to itself, which is why that last number is not the same as the first.
    A field that is not a curve has none of them.
*/
template<typename TYPE>
struct InspectorBezierType
{
    static constexpr int numComponents = 0;
    static constexpr int numPoints = 0;
    static constexpr int strideFloats = 0;
};

template<typename VALUE, int NUM_CONTROL_POINTS>
struct InspectorBezierType<Math::BezierCurve<VALUE, NUM_CONTROL_POINTS>>
{
    static constexpr int numComponents = Math::BezierNumComponents<VALUE>::value;
    static constexpr int numPoints = NUM_CONTROL_POINTS;
    static constexpr int strideFloats = static_cast<int>(sizeof(VALUE) / sizeof(float));
};

//------------------------------------------------------------------------------
/**
*/
template<typename TYPE, std::size_t i = 0>
inline void
InspectorDrawField(Game::Entity owner, ComponentId component, void* data, bool* commit)
{
    if constexpr (i < TYPE::Traits::num_fields)
    {
        if (TYPE::Traits::field_hide_in_inspector[i] && !ComponentInspection::Instance()->debug)
        {
            // Just move to the next field
            InspectorDrawField<TYPE, i + 1>(owner, component, data, commit);
        }
        else
        {
            using field_tuple = typename TYPE::Traits::field_types;
            using field_type = typename std::tuple_element<i, field_tuple>::type;
            Util::String fieldName = TYPE::Traits::field_names[i];
            fieldName.CamelCaseToWords();
            fieldName.Capitalize();
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled(fieldName.AsCharPtr());
            if (TYPE::Traits::field_descriptions[i] != nullptr)
            {
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                {
                    if (ImGui::BeginTooltip())
                    {
                        ImGui::TextDisabled(TYPE::Traits::field_typenames[i]);
                        ImGui::Text(TYPE::Traits::field_descriptions[i]);
                        ImGui::EndTooltip();
                    }
                }
            }
            ImGui::TableSetColumnIndex(1);

            ImGui::PushID(component.id + 0x125233 + reinterpret_cast<intptr_t>(data));
            ImGui::PushID((int)i);

            bool fieldCommit = false;

            if constexpr (std::is_enum<field_type>())
            {
                void* fieldData = (byte*)data + TYPE::Traits::field_byte_offsets[i];
                const char* const* names = TYPE::Traits::field_enum_names[i];
                int count = (int)TYPE::Traits::field_enum_counts[i];

                if (names != nullptr && count > 0)
                {
                    const int* const values = TYPE::Traits::field_enum_values[i];
                    const int current = (int)*(field_type*)fieldData;

                    // the field holds the enum value, the combo works on indices into the sorted
                    // name and value arrays, which only match for enums that are contiguous from zero
                    int currentIdx = 0;
                    for (int k = 1; k < count; k++)
                    {
                        if (values[k] == current)
                        {
                            currentIdx = k;
                            break;
                        }
                    }

                    if (ImGui::Combo("##enum_input", &currentIdx, names, count))
                    {
                        fieldCommit = true;
                        *(field_type*)fieldData = (field_type)values[currentIdx];
                    }
                }
                else
                {
                    // an enum we have no value names for
                    int value = (int)*(field_type*)fieldData;
                    if (ImGui::DragInt("##enum_input", &value))
                    {
                        fieldCommit = true;
                        *(field_type*)fieldData = (field_type)value;
                    }
                }
            }
            else if (ComponentInspection::DrawFunc fieldOverride = ComponentInspection::GetFieldOverride(component, TYPE::Traits::field_names[i]))
            {
                fieldOverride(owner, component, (byte*)data + TYPE::Traits::field_byte_offsets[i], &fieldCommit);
            }
            else if constexpr (std::is_same<field_type, Util::StringAtom>())
            {
                // A resource is a string atom, the type name and the resource type are what tell
                // one from a plain string. The hand written traits have no resource types
                const char* resourceType = nullptr;
                if constexpr (requires { TYPE::Traits::field_resource_types; })
                    resourceType = TYPE::Traits::field_resource_types[i];

                void* fieldData = (byte*)data + TYPE::Traits::field_byte_offsets[i];
                if (ComponentInspection::IsResourceField(TYPE::Traits::field_typenames[i], resourceType))
                    ComponentInspection::DrawResourceField(owner, component, TYPE::Traits::field_names[i], resourceType, fieldData, &fieldCommit);
                else
                    ComponentDrawFuncT<field_type>(owner, component, fieldData, &fieldCommit);
            }
            else if constexpr (InspectorBezierType<field_type>::numPoints > 0)
            {
                // The generated code names the curve type it holds, so the curve control knows how
                // the control points lie without the field having to say so
                void* fieldData = (byte*)data + TYPE::Traits::field_byte_offsets[i];
                ComponentInspection::DrawBezierField(fieldData,
                    InspectorBezierType<field_type>::numComponents,
                    InspectorBezierType<field_type>::strideFloats,
                    InspectorBezierType<field_type>::numPoints, &fieldCommit);
            }
            else if constexpr (InspectorBezierType<field_type>::numPoints > 0)
            {
                // The curve says how its control points are laid out, so the field does not have to
                void* fieldData = (byte*)data + TYPE::Traits::field_byte_offsets[i];
                ComponentInspection::DrawBezierField(fieldData,
                    InspectorBezierType<field_type>::numComponents,
                    InspectorBezierType<field_type>::strideFloats,
                    InspectorBezierType<field_type>::numPoints, &fieldCommit);
            }
            else if constexpr (InspectorRangedType<field_type>::count > 0 && requires { TYPE::Traits::field_range_min; })
            {
                // A number or vector the IDL gives a min, max or step for is held to it, the hand
                // written traits have no ranges
                void* fieldData = (byte*)data + TYPE::Traits::field_byte_offsets[i];
                const double min = TYPE::Traits::field_range_min[i];
                const double max = TYPE::Traits::field_range_max[i];
                const double step = TYPE::Traits::field_range_step[i];
                if (ComponentInspection::HasRange(min, max, step))
                {
                    ComponentInspection::DrawRangedField(InspectorRangedType<field_type>::type, InspectorRangedType<field_type>::count, fieldData, min, max, step, &fieldCommit);
                }
                else
                {
                    ComponentDrawFuncT<field_type>(owner, component, fieldData, &fieldCommit);
                }
            }
            else
            {
                ComponentDrawFuncT<field_type>(owner, component, (byte*)data + TYPE::Traits::field_byte_offsets[i], &fieldCommit);
            }

            ImGui::PopID();
            ImGui::PopID();

            if (fieldCommit)
                *commit = true;

            if constexpr (i < TYPE::Traits::num_fields - 1)
            {
                ImGui::TableNextRow();
                InspectorDrawField<TYPE, i + 1>(owner, component, data, commit);
            }
        }
    }
}

//------------------------------------------------------------------------------
/**
*/
template<typename TYPE>
inline void
ComponentDrawFuncT(Game::Entity owner, ComponentId component, void* data, bool* commit)
{
    if constexpr (requires { &TYPE::Traits::num_fields; })
    {
        if constexpr (TYPE::Traits::num_fields > 0 && !std::is_enum<TYPE>())
        {
            InspectorDrawField<TYPE>(owner, component, data, commit);
        }
    }
    return;
}

template<> void ComponentDrawFuncT<Game::Entity>(Game::Entity, ComponentId, void*, bool*);
template<> void ComponentDrawFuncT<bool>(Game::Entity, ComponentId, void*, bool*);
template<> void ComponentDrawFuncT<int>(Game::Entity, ComponentId, void*, bool*);
template<> void ComponentDrawFuncT<int64_t>(Game::Entity, ComponentId, void*, bool*);
template<> void ComponentDrawFuncT<uint>(Game::Entity, ComponentId, void*, bool*);
template<> void ComponentDrawFuncT<uint64_t>(Game::Entity, ComponentId, void*, bool*);
template<> void ComponentDrawFuncT<uint16_t>(Game::Entity, ComponentId, void*, bool*);
template<> void ComponentDrawFuncT<int16_t>(Game::Entity, ComponentId, void*, bool*);
template<> void ComponentDrawFuncT<float>(Game::Entity, ComponentId, void*, bool*);
extern void (*StringAtomComponentDrawOverride) (Game::Entity, ComponentId, void*, bool*);
template<> void ComponentDrawFuncT<Util::StringAtom>(Game::Entity, ComponentId, void*, bool*);
template<> void ComponentDrawFuncT<Math::mat4>(Game::Entity, ComponentId, void*, bool*);
template<> void ComponentDrawFuncT<Math::vec3>(Game::Entity, ComponentId, void*, bool*);
template<> void ComponentDrawFuncT<Math::vec4>(Game::Entity, ComponentId, void*, bool*);
template<> void ComponentDrawFuncT<Math::quat>(Game::Entity, ComponentId, void*, bool*);
template<> void ComponentDrawFuncT<Game::Position>(Game::Entity, ComponentId, void*, bool*);
template<> void ComponentDrawFuncT<Game::Orientation>(Game::Entity, ComponentId, void*, bool*);
template<> void ComponentDrawFuncT<Game::Scale>(Game::Entity, ComponentId, void*, bool*);
template<> void ComponentDrawFuncT<Util::Color>(Game::Entity, ComponentId, void*, bool*);
template<> void ComponentDrawFuncT<Util::BitField<16>>(Game::Entity, ComponentId, void*, bool*);
template<> void ComponentDrawFuncT<Util::BitField<32>>(Game::Entity, ComponentId, void*, bool*);
template<> void ComponentDrawFuncT<Util::BitField<64>>(Game::Entity, ComponentId, void*, bool*);

//------------------------------------------------------------------------------
/**
*/
template<typename TYPE>
inline void
ComponentStringifyValueT(const void* data, Util::String& out)
{
    if constexpr (InspectorBezierType<TYPE>::numPoints > 0)
    {
        const float* values = (const float*)data;
        out = "";
        for (int point = 0; point < InspectorBezierType<TYPE>::numPoints; point++)
        {
            out.Append(Util::String::Sprintf("p%d(", point));
            for (int c = 0; c < InspectorBezierType<TYPE>::numComponents; c++)
            {
                if (c > 0)
                    out.Append(", ");
                out.Append(Util::String::Sprintf("%g", values[point * InspectorBezierType<TYPE>::strideFloats + c]));
            }
            out.Append(") ");
        }
    }
    else
    {
        const byte* bytes = (const byte*)data;
        Util::String hex;
        for (size_t i = 0; i < sizeof(TYPE); i++)
        {
            hex.Append(Util::String::Sprintf("%02x", bytes[i]));
        }
        out = Util::String::Sprintf("<bytes[%d] %s>", (int)sizeof(TYPE), hex.AsCharPtr());
    }
}

template<> void ComponentStringifyValueT<bool>(const void*, Util::String&);
template<> void ComponentStringifyValueT<char>(const void*, Util::String&);
template<> void ComponentStringifyValueT<int8_t>(const void*, Util::String&);
template<> void ComponentStringifyValueT<uint8_t>(const void*, Util::String&);
template<> void ComponentStringifyValueT<short>(const void*, Util::String&);
template<> void ComponentStringifyValueT<unsigned short>(const void*, Util::String&);
template<> void ComponentStringifyValueT<int>(const void*, Util::String&);
template<> void ComponentStringifyValueT<unsigned int>(const void*, Util::String&);
template<> void ComponentStringifyValueT<int64_t>(const void*, Util::String&);
template<> void ComponentStringifyValueT<uint64_t>(const void*, Util::String&);
template<> void ComponentStringifyValueT<float>(const void*, Util::String&);
template<> void ComponentStringifyValueT<double>(const void*, Util::String&);
template<> void ComponentStringifyValueT<Util::StringAtom>(const void*, Util::String&);
template<> void ComponentStringifyValueT<Math::vec2>(const void*, Util::String&);
template<> void ComponentStringifyValueT<Math::vec3>(const void*, Util::String&);
template<> void ComponentStringifyValueT<Math::vec4>(const void*, Util::String&);
template<> void ComponentStringifyValueT<Math::point>(const void*, Util::String&);
template<> void ComponentStringifyValueT<Math::vector>(const void*, Util::String&);
template<> void ComponentStringifyValueT<Math::quat>(const void*, Util::String&);
template<> void ComponentStringifyValueT<Math::mat4>(const void*, Util::String&);
template<> void ComponentStringifyValueT<Util::Color>(const void*, Util::String&);
template<> void ComponentStringifyValueT<Util::BitField<16>>(const void*, Util::String&);
template<> void ComponentStringifyValueT<Util::BitField<32>>(const void*, Util::String&);
template<> void ComponentStringifyValueT<Util::BitField<64>>(const void*, Util::String&);
template<> void ComponentStringifyValueT<Game::Entity>(const void*, Util::String&);

//------------------------------------------------------------------------------
/**
*/
template<typename TYPE, std::size_t i = 0>
inline void
ComponentStringifyField(Game::Entity owner, ComponentId component, const void* data, Util::Array<Util::String>& out)
{
    if constexpr (i < TYPE::Traits::num_fields)
    {
        using field_tuple = typename TYPE::Traits::field_types;
        using field_type = typename std::tuple_element<i, field_tuple>::type;
        const void* fieldData = (const byte*)data + TYPE::Traits::field_byte_offsets[i];

        Util::String value;
        if constexpr (std::is_enum<field_type>())
        {
            // the generated traits keep the value names of enums, hand written traits may not
            const int current = (int)*(const field_type*)fieldData;
            if constexpr (requires { TYPE::Traits::field_enum_names; })
            {
                const char* const* names = TYPE::Traits::field_enum_names[i];
                const int count = (int)TYPE::Traits::field_enum_counts[i];
                const int* const values = TYPE::Traits::field_enum_values[i];
                if (names != nullptr && count > 0)
                {
                    Util::String name;
                    for (int k = 0; k < count; k++)
                    {
                        if (values[k] == current)
                        {
                            name = names[k];
                            break;
                        }
                    }
                    if (name.IsValid())
                        value = Util::String::Sprintf("%s (%d)", name.AsCharPtr(), current);
                    else
                        value = Util::String::Sprintf("(unnamed value %d)", current);
                }
                else
                {
                    value = Util::String::Sprintf("%d", current);
                }
            }
            else
            {
                value = Util::String::Sprintf("%d", current);
            }
        }
        else
        {
            ComponentStringifyValueT<field_type>(fieldData, value);
        }

        out.Append(Util::String::Sprintf("%s = %s", TYPE::Traits::field_names[i], value.AsCharPtr()));
        ComponentStringifyField<TYPE, i + 1>(owner, component, data, out);
    }
}

//------------------------------------------------------------------------------
/**
*/
template<typename TYPE>
inline void
ComponentStringifyFuncT(Game::Entity owner, ComponentId component, const void* data, Util::Array<Util::String>& out)
{
    if constexpr (requires { &TYPE::Traits::num_fields; })
    {
        if constexpr (TYPE::Traits::num_fields > 0 && !std::is_enum<TYPE>())
        {
            ComponentStringifyField<TYPE>(owner, component, data, out);
        }
    }
}

//------------------------------------------------------------------------------
/**
    The Game::Entity traits don't carry a field type list, so the generic field
    walking above can't be used for it. This mirrors the inspector draw
    specialization of the same name.
*/
template<> void ComponentStringifyFuncT<Game::Entity>(Game::Entity, ComponentId, const void*, Util::Array<Util::String>&);

//------------------------------------------------------------------------------
/**
*/
template<typename COMPONENT_TYPE>
void
ComponentInspection::Register(ComponentId component)
{
    ComponentInspection* reg = Instance();
    while (reg->inspectors.Size() <= component.id)
    {
        IndexT first = reg->inspectors.Size();
        reg->inspectors.Grow();
        reg->inspectors.Resize(reg->inspectors.Capacity());
        reg->inspectors.Fill(first, reg->inspectors.Size() - first, nullptr);
    }
    while (reg->stringifiers.Size() <= component.id)
    {
        IndexT first = reg->stringifiers.Size();
        reg->stringifiers.Grow();
        reg->stringifiers.Resize(reg->stringifiers.Capacity());
        reg->stringifiers.Fill(first, reg->stringifiers.Size() - first, nullptr);
    }

    n_assert(reg->inspectors[component.id] == nullptr);
    reg->inspectors[component.id] = &Game::ComponentDrawFuncT<COMPONENT_TYPE>;
    reg->stringifiers[component.id] = &Game::ComponentStringifyFuncT<COMPONENT_TYPE>;
}

} // namespace Game
