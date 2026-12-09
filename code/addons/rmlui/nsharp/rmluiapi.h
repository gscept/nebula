#pragma once
//------------------------------------------------------------------------------
/**
    rmlui/nsharp/rmluiapi.h

    The RmlUi addon as a C boundary for the managed runtime (nsharp). The C#
    side is Nebula.Ui in the NebulaUi assembly.

    Documents and elements cross the boundary as 64 bit handles: a slot index
    and a generation. A handle to an element RmlUi has destroyed reads as
    invalid instead of pointing at freed memory, so a script can hold on to an
    element across frames. Check it with RmlUiElementIsValid, every other call
    asserts on a destroyed element.

    Strings go in as UTF-8. Functions that return a string write it into a
    caller buffer and return the length it needs without the terminator, so
    the caller can retry with a larger buffer.

    Event listeners and data events call back into managed code through a
    function pointer and an opaque user value (a GCHandle on the managed side).
    The release callback is called once RmlUi drops the listener, which is when
    the managed side frees its handle.

    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "nsharp/nsconfig.h"

namespace RmlUi
{
namespace Api
{

/// called for an event, with the element the listener is on and the element the event started at
typedef void (*EventCallback)(intptr_t userData, uint64_t currentElement, uint64_t targetElement);
/// called once RmlUi drops a listener
typedef void (*ReleaseCallback)(intptr_t userData);

/// load a font face (ttf, otf...)
NEBULA_EXPORT bool RmlUiLoadFontFace(const char* path, bool fallback);
/// load a document, hidden until shown, returns 0 on failure
NEBULA_EXPORT uint64_t RmlUiLoadDocument(const char* path);
/// show a document
NEBULA_EXPORT void RmlUiDocumentShow(uint64_t document);
/// hide a document
NEBULA_EXPORT void RmlUiDocumentHide(uint64_t document);
/// close a document, its elements become invalid
NEBULA_EXPORT void RmlUiDocumentClose(uint64_t document);
/// check if RmlUi is running. At shutdown it stops before scripts unload
NEBULA_EXPORT bool RmlUiIsActive();
/// set the pixels of an image the application draws (premultiplied RGBA8, width * height * 4 bytes), shown with src="image:name"
NEBULA_EXPORT void RmlUiSetImage(const char* name, int width, int height, const uint8_t* rgba);
/// show or hide the RmlUi debugger
NEBULA_EXPORT void RmlUiSetDebuggerVisible(bool visible);

/// check if a handle still refers to a live element
NEBULA_EXPORT bool RmlUiElementIsValid(uint64_t element);
/// find an element by id in the subtree of an element (or document), returns 0 if there is none
NEBULA_EXPORT uint64_t RmlUiElementGetElementById(uint64_t element, const char* id);
/// get the document an element is in
NEBULA_EXPORT uint64_t RmlUiElementGetDocument(uint64_t element);
/// get the element's inner RML
NEBULA_EXPORT int RmlUiElementGetInnerRml(uint64_t element, char* buffer, int bufferSize);
/// replace the element's content with RML
NEBULA_EXPORT void RmlUiElementSetInnerRml(uint64_t element, const char* rml);
/// get an attribute as a string
NEBULA_EXPORT int RmlUiElementGetAttribute(uint64_t element, const char* name, char* buffer, int bufferSize);
/// set an attribute
NEBULA_EXPORT void RmlUiElementSetAttribute(uint64_t element, const char* name, const char* value);
/// remove an attribute
NEBULA_EXPORT void RmlUiElementRemoveAttribute(uint64_t element, const char* name);
/// set or clear a class
NEBULA_EXPORT void RmlUiElementSetClass(uint64_t element, const char* name, bool active);
/// check for a class
NEBULA_EXPORT bool RmlUiElementIsClassSet(uint64_t element, const char* name);
/// set an RCSS property from its string form, returns false if it doesn't parse
NEBULA_EXPORT bool RmlUiElementSetProperty(uint64_t element, const char* name, const char* value);
/// remove a local RCSS property
NEBULA_EXPORT void RmlUiElementRemoveProperty(uint64_t element, const char* name);
/// get the value of a form control (input, select, textarea)
NEBULA_EXPORT int RmlUiElementGetValue(uint64_t element, char* buffer, int bufferSize);
/// set the value of a form control
NEBULA_EXPORT void RmlUiElementSetValue(uint64_t element, const char* value);
/// focus an element
NEBULA_EXPORT bool RmlUiElementFocus(uint64_t element);
/// add a listener for an event ("click", "change", "mouseover"...)
NEBULA_EXPORT uint64_t RmlUiElementAddEventListener(uint64_t element, const char* event, EventCallback callback, ReleaseCallback release, intptr_t userData);
/// remove a listener, which calls its release callback. Does nothing for a listener whose element is gone
NEBULA_EXPORT void RmlUiRemoveEventListener(uint64_t listener);

/// create a data model, bind its variables before loading documents that use it
NEBULA_EXPORT void RmlUiCreateDataModel(const char* model);
/// remove a data model and its component bindings
NEBULA_EXPORT void RmlUiRemoveDataModel(const char* model);
/// bind a component of an entity as a variable of a data model
NEBULA_EXPORT void RmlUiBindComponent(const char* model, const char* name, uint64_t entity, uint32_t component);
/// bind a data event (data-event-click="name"), the callback gets the element the event is on
NEBULA_EXPORT void RmlUiBindDataEvent(const char* model, const char* name, EventCallback callback, intptr_t userData);
/// mark a data model variable dirty so views update
NEBULA_EXPORT void RmlUiDirtyVariable(const char* model, const char* name);

/// drop all handles and listeners, called when RmlUi shuts down
void DiscardHandles();

} // namespace Api
} // namespace RmlUi
