#pragma once
//------------------------------------------------------------------------------
/**
    @file rmlui/rmluidatabinding.h

    Binds game components to RmlUi data models.

    A bound component shows up in the data model as a struct variable whose
    members are the component's fields, read from and written to the entity
    in place. With a binding named "stats" for a component with a float field
    "health":

        <div data-model="hud">{{ stats.health }}</div>
        <input type="range" data-value="stats.health"/>

    Supported field types: bool, the integer types, float, double, vec2/3/4,
    point, vector, quat (members x, y, z, w), int2 (x, y), color (r, g, b, a),
    string, stringatom, resource and entity (read only, the entity id).
    Other field types (arrays, enums, custom types) read as empty and log a
    warning when the component is first bound.

    The component is looked up through the world every time it is read, so the
    binding follows the entity when it moves between tables. Reading a binding
    whose entity is gone, or no longer has the component, asserts: point it at
    another entity with SetBindingEntity, or unbind the model, before that
    happens. Bound variables are marked dirty every frame, so views pick up
    changes the game makes. Writes from the UI go straight into the component.

    Usage:

        Rml::DataModelConstructor model = RmlUi::RmlUiContext::GetContext()->CreateDataModel("hud");
        RmlUi::BindComponent<Game::PlayerStats>("hud", "stats", world, player);
        // bind everything before loading documents that use the model
        RmlUi::RmlUiContext::LoadDocument("data:ui/hud.rml")->Show();

        // before removing the model
        RmlUi::UnbindComponents("hud");
        RmlUi::RmlUiContext::GetContext()->RemoveDataModel("hud");

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "game/entity.h"
#include "game/component.h"
#include "util/string.h"

namespace Game
{
class World;
}

namespace RmlUi
{

/// a component bound to a data model variable, owned by the addon
struct ComponentBinding;

/// bind a component of an entity as variable 'name' of an existing data model
ComponentBinding* BindComponent(const Util::String& model, const Util::String& name, Game::World* world, Game::Entity entity, Game::ComponentId component);
/// bind a component of an entity as variable 'name' of an existing data model
template <typename COMPONENT> ComponentBinding* BindComponent(const Util::String& model, const Util::String& name, Game::World* world, Game::Entity entity);
/// point a binding at another entity, e.g. when the player character changes
void SetBindingEntity(ComponentBinding* binding, Game::Entity entity);
/// get the entity a binding reads from
Game::Entity GetBindingEntity(const ComponentBinding* binding);
/// release the bindings of a data model, call before removing the model from the context
void UnbindComponents(const Util::String& model);

/// mark all bound variables dirty, called every frame by RmlUiContext
void UpdateComponentBindings();
/// release all bindings and type definitions, called when RmlUi shuts down
void DiscardComponentBindings();

//------------------------------------------------------------------------------
/**
*/
template <typename COMPONENT>
inline ComponentBinding*
BindComponent(const Util::String& model, const Util::String& name, Game::World* world, Game::Entity entity)
{
    return BindComponent(model, name, world, entity, Game::GetComponentId<COMPONENT>());
}

} // namespace RmlUi
