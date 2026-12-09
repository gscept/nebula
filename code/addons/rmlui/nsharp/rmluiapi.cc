//------------------------------------------------------------------------------
//  rmluiapi.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "render/stdneb.h"
#include "rmluiapi.h"
#include "rmlui/rmluicontext.h"
#include "rmlui/rmluidatabinding.h"
#include "game/world.h"

#include <RmlUi/Core.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>

namespace RmlUi
{
namespace Api
{

namespace
{

//------------------------------------------------------------------------------
/**
    Handles to elements: a slot index and a generation. A slot keeps an
    observer, so a handle to an element that has been destroyed looks up as
    nullptr. Looking up the same element again returns the same handle.
*/
struct Slot
{
    Rml::ObserverPtr<Rml::Element> element;
    uint32_t generation = 1;
};
Util::Array<Slot> slots;
Util::Array<uint32_t> freeSlots;
Util::Dictionary<Rml::Element*, uint32_t> slotOfElement;

//------------------------------------------------------------------------------
/**
    The element of a handle, nullptr if RmlUi has destroyed it
*/
Rml::Element*
Lookup(uint64_t handle)
{
    const uint32_t index = (uint32_t)(handle & 0xFFFFFFFF);
    const uint32_t generation = (uint32_t)(handle >> 32);
    n_assert2(index > 0 && index <= (uint32_t)slots.Size(), "RmlUi: not an element handle");
    const Slot& slot = slots[index - 1];
    if (slot.generation != generation)
    {
        return nullptr;
    }
    return slot.element.get();
}

//------------------------------------------------------------------------------
/**
    The element of a handle, which has to be alive
*/
Rml::Element*
Resolve(uint64_t handle)
{
    Rml::Element* element = Lookup(handle);
    n_assert2(element != nullptr, "RmlUi: the element of this handle has been destroyed, check IsValid first");
    return element;
}

//------------------------------------------------------------------------------
/**
*/
uint64_t
HandleOf(Rml::Element* element)
{
    if (element == nullptr)
    {
        return 0;
    }

    IndexT i = slotOfElement.FindIndex(element);
    if (i != InvalidIndex)
    {
        const uint32_t index = slotOfElement.ValueAtIndex(i);
        Slot& slot = slots[index];
        if (slot.element.get() == element)
        {
            return ((uint64_t)slot.generation << 32) | (index + 1);
        }

        // the element at this address is another one than the slot was made for, which died
        slot.element.reset();
        slot.generation++;
        freeSlots.Append(index);
        slotOfElement.EraseAtIndex(i);
    }

    uint32_t index;
    if (!freeSlots.IsEmpty())
    {
        index = freeSlots.Back();
        freeSlots.EraseBack();
    }
    else
    {
        index = (uint32_t)slots.Size();
        slots.Append(Slot());
    }
    slots[index].element = element->GetObserverPtr();
    slotOfElement.Add(element, index);
    return ((uint64_t)slots[index].generation << 32) | (index + 1);
}

//------------------------------------------------------------------------------
/**
    Copies a string into a caller buffer, returns the length it needs. A null
    buffer asks for the length only.
*/
int
CopyOut(const Rml::String& value, char* buffer, int bufferSize)
{
    const int length = (int)value.size();
    if (buffer != nullptr)
    {
        n_assert(bufferSize > 0);
        const int count = Math::min(length, bufferSize - 1);
        Memory::Copy(value.data(), buffer, count);
        buffer[count] = 0;
    }
    return length;
}

//------------------------------------------------------------------------------
/**
    The form control of a handle
*/
Rml::ElementFormControl*
ResolveFormControl(uint64_t handle)
{
    auto* control = rmlui_dynamic_cast<Rml::ElementFormControl*>(Resolve(handle));
    n_assert2(control != nullptr, "RmlUi: the element is not a form control (input, select, textarea)");
    return control;
}

//------------------------------------------------------------------------------
/**
    The data model with a name, which has to exist
*/
Rml::DataModelConstructor
GetModel(const char* model)
{
    Rml::DataModelConstructor constructor = RmlUiContext::GetContext()->GetDataModel(model);
    n_assert2(constructor, "RmlUi: there is no data model with this name");
    return constructor;
}

//------------------------------------------------------------------------------
/**
*/
class ManagedListener final : public Rml::EventListener
{
public:
    ManagedListener(uint64_t listenerId, const char* eventName, Rml::Element* listenerElement, EventCallback eventCallback, ReleaseCallback releaseCallback, intptr_t listenerUserData)
        : id(listenerId)
        , event(eventName)
        , element(listenerElement->GetObserverPtr())
        , callback(eventCallback)
        , release(releaseCallback)
        , userData(listenerUserData)
    {
    }

    void
    ProcessEvent(Rml::Event& rmlEvent) override
    {
        this->callback(this->userData, HandleOf(rmlEvent.GetCurrentElement()), HandleOf(rmlEvent.GetTargetElement()));
    }

    void OnDetach(Rml::Element* element) override;

    uint64_t id;
    Util::String event;
    Rml::ObserverPtr<Rml::Element> element;
    EventCallback callback;
    ReleaseCallback release;
    intptr_t userData;
};
Util::Dictionary<uint64_t, ManagedListener*> listeners;
uint64_t nextListenerId = 1;

//------------------------------------------------------------------------------
/**
    Called when the listener is removed and when its element is destroyed
*/
void
ManagedListener::OnDetach(Rml::Element*)
{
    listeners.Erase(this->id);
    this->release(this->userData);
    delete this;
}

} // namespace

//------------------------------------------------------------------------------
/**
*/
bool
RmlUiLoadFontFace(const char* path, bool fallback)
{
    return RmlUiContext::LoadFontFace(path, fallback);
}

//------------------------------------------------------------------------------
/**
*/
uint64_t
RmlUiLoadDocument(const char* path)
{
    return HandleOf(RmlUiContext::LoadDocument(path));
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiDocumentShow(uint64_t document)
{
    Rml::ElementDocument* doc = Resolve(document)->GetOwnerDocument();
    n_assert(doc != nullptr);
    doc->Show();
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiDocumentHide(uint64_t document)
{
    Rml::ElementDocument* doc = Resolve(document)->GetOwnerDocument();
    n_assert(doc != nullptr);
    doc->Hide();
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiDocumentClose(uint64_t document)
{
    Rml::ElementDocument* doc = Resolve(document)->GetOwnerDocument();
    n_assert(doc != nullptr);
    doc->Close();
}

//------------------------------------------------------------------------------
/**
*/
bool
RmlUiIsActive()
{
    return RmlUiContext::IsActive();
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiSetImage(const char* name, int width, int height, const uint8_t* rgba)
{
    if (RmlUiContext::IsActive())
    {
        RmlUiContext::SetImage(name, width, height, rgba);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiSetDebuggerVisible(bool visible)
{
    RmlUiContext::SetDebuggerVisible(visible);
}

//------------------------------------------------------------------------------
/**
*/
bool
RmlUiElementIsValid(uint64_t element)
{
    return Lookup(element) != nullptr;
}

//------------------------------------------------------------------------------
/**
*/
uint64_t
RmlUiElementGetElementById(uint64_t element, const char* id)
{
    Rml::Element* root = Resolve(element);
    if (root->GetId() == id)
    {
        return element;
    }
    return HandleOf(root->GetElementById(id));
}

//------------------------------------------------------------------------------
/**
*/
uint64_t
RmlUiElementGetDocument(uint64_t element)
{
    return HandleOf(Resolve(element)->GetOwnerDocument());
}

//------------------------------------------------------------------------------
/**
*/
int
RmlUiElementGetInnerRml(uint64_t element, char* buffer, int bufferSize)
{
    return CopyOut(Resolve(element)->GetInnerRML(), buffer, bufferSize);
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiElementSetInnerRml(uint64_t element, const char* rml)
{
    Resolve(element)->SetInnerRML(rml);
}

//------------------------------------------------------------------------------
/**
*/
int
RmlUiElementGetAttribute(uint64_t element, const char* name, char* buffer, int bufferSize)
{
    return CopyOut(Resolve(element)->GetAttribute<Rml::String>(name, ""), buffer, bufferSize);
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiElementSetAttribute(uint64_t element, const char* name, const char* value)
{
    Resolve(element)->SetAttribute(name, Rml::String(value));
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiElementRemoveAttribute(uint64_t element, const char* name)
{
    Resolve(element)->RemoveAttribute(name);
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiElementSetClass(uint64_t element, const char* name, bool active)
{
    Resolve(element)->SetClass(name, active);
}

//------------------------------------------------------------------------------
/**
*/
bool
RmlUiElementIsClassSet(uint64_t element, const char* name)
{
    return Resolve(element)->IsClassSet(name);
}

//------------------------------------------------------------------------------
/**
*/
bool
RmlUiElementSetProperty(uint64_t element, const char* name, const char* value)
{
    return Resolve(element)->SetProperty(name, value);
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiElementRemoveProperty(uint64_t element, const char* name)
{
    Resolve(element)->RemoveProperty(name);
}

//------------------------------------------------------------------------------
/**
*/
int
RmlUiElementGetValue(uint64_t element, char* buffer, int bufferSize)
{
    return CopyOut(ResolveFormControl(element)->GetValue(), buffer, bufferSize);
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiElementSetValue(uint64_t element, const char* value)
{
    ResolveFormControl(element)->SetValue(value);
}

//------------------------------------------------------------------------------
/**
*/
bool
RmlUiElementFocus(uint64_t element)
{
    return Resolve(element)->Focus();
}

//------------------------------------------------------------------------------
/**
*/
uint64_t
RmlUiElementAddEventListener(uint64_t element, const char* event, EventCallback callback, ReleaseCallback release, intptr_t userData)
{
    n_assert(callback != nullptr && release != nullptr);
    Rml::Element* e = Resolve(element);
    const uint64_t id = nextListenerId++;
    ManagedListener* listener = new ManagedListener(id, event, e, callback, release, userData);
    listeners.Add(id, listener);
    e->AddEventListener(event, listener);
    return id;
}

//------------------------------------------------------------------------------
/**
    A listener whose element has been destroyed is already gone, removing it
    again does nothing
*/
void
RmlUiRemoveEventListener(uint64_t listenerId)
{
    IndexT i = listeners.FindIndex(listenerId);
    if (i == InvalidIndex)
    {
        return;
    }
    ManagedListener* listener = listeners.ValueAtIndex(i);
    // the listener is erased when its element dies, so the element is alive here.
    // Removing calls OnDetach, which releases and deletes the listener
    Rml::Element* element = listener->element.get();
    n_assert(element != nullptr);
    element->RemoveEventListener(listener->event.AsCharPtr(), listener);
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiCreateDataModel(const char* model)
{
    const bool created = (bool)RmlUiContext::GetContext()->CreateDataModel(model);
    n_assert2(created, "RmlUi: a data model with this name exists");
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiRemoveDataModel(const char* model)
{
    UnbindComponents(model);
    const bool removed = RmlUiContext::GetContext()->RemoveDataModel(model);
    n_assert2(removed, "RmlUi: there is no data model with this name");
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiBindComponent(const char* model, const char* name, uint64_t entityId, uint32_t component)
{
    const Game::Entity entity = Game::Entity::FromId(Ids::Id64(entityId));
    Game::World* world = Game::GetWorld(Game::WorldId(entity.world));
    n_assert2(world != nullptr, "RmlUi: the entity's world doesn't exist");
    BindComponent(model, name, world, entity, Game::ComponentId(component));
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiBindDataEvent(const char* model, const char* name, EventCallback callback, intptr_t userData)
{
    n_assert(callback != nullptr);
    const bool bound = GetModel(model).BindEventCallback(name, [callback, userData](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList&)
    {
        callback(userData, HandleOf(event.GetCurrentElement()), HandleOf(event.GetTargetElement()));
    });
    n_assert2(bound, "RmlUi: the data model already has an event with this name");
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiDirtyVariable(const char* model, const char* name)
{
    GetModel(model).GetModelHandle().DirtyVariable(name);
}

//------------------------------------------------------------------------------
/**
*/
void
DiscardHandles()
{
    // RmlUi has destroyed its elements at this point, which detached and released the listeners
    n_assert(listeners.IsEmpty());
    slots.Clear();
    freeSlots.Clear();
    slotOfElement.Clear();
}

} // namespace Api
} // namespace RmlUi
