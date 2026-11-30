//------------------------------------------------------------------------------
//  rmluidatabinding.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "render/stdneb.h"
#include "rmluidatabinding.h"
#include "rmluicontext.h"
#include "game/world.h"
#include "memdb/attributeregistry.h"
#include "util/stringatom.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/DataVariable.h>

namespace RmlUi
{

//------------------------------------------------------------------------------
/**
*/
struct ComponentBinding
{
    Game::World* world;
    Game::Entity entity;
    Game::ComponentId component;
    Util::String model;
    Util::String name;
    Rml::DataModelHandle handle;
};

namespace
{

/// How a component field is read and written
enum class FieldType : uint8_t
{
    Unsupported,
    Bool,
    UInt8,
    Int16,
    UInt16,
    Int32,
    UInt32,
    Int64,
    UInt64,
    Float,
    Double,
    String,
    StringAtom,
    Entity,
};

//------------------------------------------------------------------------------
/**
    A scalar field, the type decides how the value at the pointer is read and
    written. Unsupported fields read as empty and ignore writes.
*/
class ScalarDefinition final : public Rml::VariableDefinition
{
public:
    explicit ScalarDefinition(FieldType type)
        : VariableDefinition(Rml::DataVariableType::Scalar)
        , type(type)
    {
    }

    bool
    Get(void* ptr, Rml::Variant& variant) override
    {
        switch (this->type)
        {
            case FieldType::Unsupported:
                variant.Clear();
                break;
            case FieldType::Bool:
                variant = *static_cast<const bool*>(ptr);
                break;
            case FieldType::UInt8:
                variant = (int)*static_cast<const uint8_t*>(ptr);
                break;
            case FieldType::Int16:
                variant = (int)*static_cast<const int16_t*>(ptr);
                break;
            case FieldType::UInt16:
                variant = (int)*static_cast<const uint16_t*>(ptr);
                break;
            case FieldType::Int32:
                variant = *static_cast<const int32_t*>(ptr);
                break;
            case FieldType::UInt32:
                variant = (int64_t)*static_cast<const uint32_t*>(ptr);
                break;
            case FieldType::Int64:
                variant = *static_cast<const int64_t*>(ptr);
                break;
            case FieldType::UInt64:
                variant = *static_cast<const uint64_t*>(ptr);
                break;
            case FieldType::Float:
                variant = *static_cast<const float*>(ptr);
                break;
            case FieldType::Double:
                variant = *static_cast<const double*>(ptr);
                break;
            case FieldType::String:
                variant = Rml::String(static_cast<const Util::String*>(ptr)->AsCharPtr());
                break;
            case FieldType::StringAtom:
            {
                const Util::StringAtom& atom = *static_cast<const Util::StringAtom*>(ptr);
                variant = Rml::String(atom.IsValid() ? atom.Value() : "");
                break;
            }
            case FieldType::Entity:
                variant = (uint64_t)(Ids::Id64)*static_cast<const Game::Entity*>(ptr);
                break;
        }
        return true;
    }

    bool
    Set(void* ptr, const Rml::Variant& variant) override
    {
        switch (this->type)
        {
            case FieldType::Unsupported:
            case FieldType::Entity:
                return false;
            case FieldType::Bool:
                return variant.GetInto(*static_cast<bool*>(ptr));
            case FieldType::UInt8:
            case FieldType::Int16:
            case FieldType::UInt16:
            {
                int value;
                if (!variant.GetInto(value))
                {
                    return false;
                }
                if (this->type == FieldType::UInt8)
                {
                    *static_cast<uint8_t*>(ptr) = (uint8_t)value;
                }
                else if (this->type == FieldType::Int16)
                {
                    *static_cast<int16_t*>(ptr) = (int16_t)value;
                }
                else
                {
                    *static_cast<uint16_t*>(ptr) = (uint16_t)value;
                }
                return true;
            }
            case FieldType::Int32:
                return variant.GetInto(*static_cast<int32_t*>(ptr));
            case FieldType::UInt32:
            {
                int64_t value;
                if (!variant.GetInto(value))
                {
                    return false;
                }
                *static_cast<uint32_t*>(ptr) = (uint32_t)value;
                return true;
            }
            case FieldType::Int64:
                return variant.GetInto(*static_cast<int64_t*>(ptr));
            case FieldType::UInt64:
                return variant.GetInto(*static_cast<uint64_t*>(ptr));
            case FieldType::Float:
                return variant.GetInto(*static_cast<float*>(ptr));
            case FieldType::Double:
                return variant.GetInto(*static_cast<double*>(ptr));
            case FieldType::String:
            case FieldType::StringAtom:
            {
                Rml::String value;
                if (!variant.GetInto(value))
                {
                    return false;
                }
                if (this->type == FieldType::String)
                {
                    *static_cast<Util::String*>(ptr) = value.c_str();
                }
                else
                {
                    *static_cast<Util::StringAtom*>(ptr) = value.c_str();
                }
                return true;
            }
        }
        return false;
    }

private:
    FieldType type;
};

//------------------------------------------------------------------------------
/**
    Vector fields: named members over consecutive elements of one scalar type
*/
class VectorDefinition final : public Rml::VariableDefinition
{
public:
    VectorDefinition(const char* const* members, SizeT numMembers, SizeT elementSize, ScalarDefinition* element)
        : VariableDefinition(Rml::DataVariableType::Struct)
        , members(members)
        , numMembers(numMembers)
        , elementSize(elementSize)
        , element(element)
    {
    }

    Rml::DataVariable
    Child(void* ptr, const Rml::DataAddressEntry& address) override
    {
        for (IndexT i = 0; i < this->numMembers; i++)
        {
            if (address.name == this->members[i])
            {
                return Rml::DataVariable(this->element, static_cast<byte*>(ptr) + i * this->elementSize);
            }
        }
        return Rml::DataVariable();
    }

    Rml::StringList
    ReflectMemberNames() override
    {
        return Rml::StringList(this->members, this->members + this->numMembers);
    }

private:
    const char* const* members;
    SizeT numMembers;
    SizeT elementSize;
    ScalarDefinition* element;
};

ScalarDefinition unsupportedDefinition(FieldType::Unsupported);
ScalarDefinition boolDefinition(FieldType::Bool);
ScalarDefinition uint8Definition(FieldType::UInt8);
ScalarDefinition int16Definition(FieldType::Int16);
ScalarDefinition uint16Definition(FieldType::UInt16);
ScalarDefinition int32Definition(FieldType::Int32);
ScalarDefinition uint32Definition(FieldType::UInt32);
ScalarDefinition int64Definition(FieldType::Int64);
ScalarDefinition uint64Definition(FieldType::UInt64);
ScalarDefinition floatDefinition(FieldType::Float);
ScalarDefinition doubleDefinition(FieldType::Double);
ScalarDefinition stringDefinition(FieldType::String);
ScalarDefinition stringAtomDefinition(FieldType::StringAtom);
ScalarDefinition entityDefinition(FieldType::Entity);

const char* const xyzw[] = { "x", "y", "z", "w" };
const char* const rgba[] = { "r", "g", "b", "a" };
VectorDefinition vec2Definition(xyzw, 2, sizeof(float), &floatDefinition);
VectorDefinition vec3Definition(xyzw, 3, sizeof(float), &floatDefinition);
VectorDefinition vec4Definition(xyzw, 4, sizeof(float), &floatDefinition);
VectorDefinition colorDefinition(rgba, 4, sizeof(float), &floatDefinition);
VectorDefinition int2Definition(xyzw, 2, sizeof(int32_t), &int32Definition);

//------------------------------------------------------------------------------
/**
    A component type: its fields as struct members. The pointer RmlUi hands
    back is the binding, the component is looked up through the world on every
    access.
*/
class ComponentDefinition final : public Rml::VariableDefinition
{
public:
    struct Field
    {
        Util::String name;
        Rml::VariableDefinition* definition;
        size_t offset;
    };

    explicit ComponentDefinition(Game::ComponentInterface* component)
        : VariableDefinition(Rml::DataVariableType::Struct)
    {
        const char** names = component->GetFieldNames();
        const char** typenames = component->GetFieldTypenames();
        const size_t* offsets = component->GetFieldByteOffsets();
        for (size_t i = 0; i < component->GetNumFields(); i++)
        {
            // the C++ type names the IDL compiler writes into component traits
            const Util::String type = typenames[i];
            Rml::VariableDefinition* definition = &unsupportedDefinition;
            if (type == "bool")
            {
                definition = &boolDefinition;
            }
            else if (type == "byte" || type == "uint8_t")
            {
                definition = &uint8Definition;
            }
            else if (type == "short" || type == "int16_t")
            {
                definition = &int16Definition;
            }
            else if (type == "ushort" || type == "uint16_t")
            {
                definition = &uint16Definition;
            }
            else if (type == "int" || type == "int32_t")
            {
                definition = &int32Definition;
            }
            else if (type == "uint" || type == "uint32_t")
            {
                definition = &uint32Definition;
            }
            else if (type == "int64_t")
            {
                definition = &int64Definition;
            }
            else if (type == "uint64_t")
            {
                definition = &uint64Definition;
            }
            else if (type == "float" || type == "Math::scalar")
            {
                definition = &floatDefinition;
            }
            else if (type == "double")
            {
                definition = &doubleDefinition;
            }
            else if (type == "Math::vec2")
            {
                definition = &vec2Definition;
            }
            else if (type == "Math::vec3" || type == "Math::point" || type == "Math::vector")
            {
                definition = &vec3Definition;
            }
            else if (type == "Math::vec4" || type == "Math::quat")
            {
                definition = &vec4Definition;
            }
            else if (type == "Math::int2")
            {
                definition = &int2Definition;
            }
            else if (type == "Util::Color")
            {
                definition = &colorDefinition;
            }
            else if (type == "Util::String")
            {
                definition = &stringDefinition;
            }
            else if (type == "Util::StringAtom" || type == "Resources::ResourceName")
            {
                definition = &stringAtomDefinition;
            }
            else if (type == "Game::Entity")
            {
                definition = &entityDefinition;
            }
            else
            {
                n_warning("RmlUi: field '%s' of component '%s' has type '%s', which can't be bound, it reads as empty\n",
                    names[i], component->GetFullyQualifiedName(), typenames[i]);
            }
            this->fields.Append({ names[i], definition, offsets[i] });
        }
    }

    Rml::DataVariable
    Child(void* ptr, const Rml::DataAddressEntry& address) override
    {
        const ComponentBinding* binding = static_cast<const ComponentBinding*>(ptr);
        for (const Field& field : this->fields)
        {
            if (field.name != address.name.c_str())
            {
                continue;
            }
            n_assert2(binding->world->IsValid(binding->entity), "RmlUi: a component binding refers to a deleted entity, rebind or unbind it");
            byte* data = binding->world->FindComponentData(binding->entity, binding->component);
            n_assert2(data != nullptr, "RmlUi: a component binding refers to an entity without the component, rebind or unbind it");
            return Rml::DataVariable(field.definition, data + field.offset);
        }
        return Rml::DataVariable();
    }

    Rml::StringList
    ReflectMemberNames() override
    {
        Rml::StringList names;
        for (const Field& field : this->fields)
        {
            names.push_back(field.name.AsCharPtr());
        }
        return names;
    }

private:
    Util::Array<Field> fields;
};

Util::Array<ComponentBinding*> bindings;
Util::Dictionary<Game::ComponentId, ComponentDefinition*> definitions;

} // namespace

//------------------------------------------------------------------------------
/**
*/
ComponentBinding*
BindComponent(const Util::String& model, const Util::String& name, Game::World* world, Game::Entity entity, Game::ComponentId component)
{
    n_assert(world != nullptr);
    Rml::DataModelConstructor constructor = RmlUiContext::GetContext()->GetDataModel(model.AsCharPtr());
    n_assert2(constructor, "RmlUi: create the data model before binding components to it");

    IndexT i = definitions.FindIndex(component);
    if (i == InvalidIndex)
    {
        auto* cInterface = static_cast<Game::ComponentInterface*>(MemDb::AttributeRegistry::GetAttribute(component));
        definitions.Add(component, new ComponentDefinition(cInterface));
        i = definitions.FindIndex(component);
    }

    ComponentBinding* binding = new ComponentBinding{ world, entity, component, model, name, constructor.GetModelHandle() };
    const bool bound = constructor.BindCustomDataVariable(name.AsCharPtr(), Rml::DataVariable(definitions.ValueAtIndex(i), binding));
    n_assert2(bound, "RmlUi: the data model already has a variable with this name");
    bindings.Append(binding);
    return binding;
}

//------------------------------------------------------------------------------
/**
*/
void
SetBindingEntity(ComponentBinding* binding, Game::Entity entity)
{
    n_assert(binding != nullptr);
    binding->entity = entity;
    binding->handle.DirtyVariable(binding->name.AsCharPtr());
}

//------------------------------------------------------------------------------
/**
*/
Game::Entity
GetBindingEntity(const ComponentBinding* binding)
{
    n_assert(binding != nullptr);
    return binding->entity;
}

//------------------------------------------------------------------------------
/**
*/
void
UnbindComponents(const Util::String& model)
{
    for (IndexT i = bindings.Size() - 1; i >= 0; i--)
    {
        if (bindings[i]->model == model)
        {
            delete bindings[i];
            bindings.EraseIndex(i);
        }
    }
}

//------------------------------------------------------------------------------
/**
*/
void
UpdateComponentBindings()
{
    for (ComponentBinding* binding : bindings)
    {
        binding->handle.DirtyVariable(binding->name.AsCharPtr());
    }
}

//------------------------------------------------------------------------------
/**
*/
void
DiscardComponentBindings()
{
    for (ComponentBinding* binding : bindings)
    {
        delete binding;
    }
    bindings.Clear();
    for (IndexT i = 0; i < definitions.Size(); i++)
    {
        delete definitions.ValueAtIndex(i);
    }
    definitions.Clear();
}

} // namespace RmlUi
