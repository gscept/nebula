//------------------------------------------------------------------------------
//  @file nsharp/propertyextension.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "application/stdneb.h"
#include "propertyextension.h"
#include "nsharpserver.h"
#include "coreclr_delegates.h"

namespace Scripting
{

// The managed entry points, as the delegate pointers the server answers with. The signatures have to
// match the [UnmanagedCallersOnly] methods in NebulaEngine.AppEntry exactly.
typedef int(CORECLR_DELEGATE_CALLTYPE* SerializePropertiesFn)(uint64_t, void*, int);
typedef int(CORECLR_DELEGATE_CALLTYPE* ApplyPropertiesFn)(uint64_t, const char*, int);
typedef void(CORECLR_DELEGATE_CALLTYPE* DrawPropertiesFn)(uint64_t);
typedef int(CORECLR_DELEGATE_CALLTYPE* HasPropertyFn)(uint64_t, const char*, int);
typedef int(CORECLR_DELEGATE_CALLTYPE* DefaultPropertyJsonFn)(const char*, int, void*, int);
typedef int(CORECLR_DELEGATE_CALLTYPE* SerializeKeysFn)(uint64_t, const char*, int, void*, int);
typedef int(CORECLR_DELEGATE_CALLTYPE* JsonKeysFn)(const char*, int, void*, int);
typedef int(CORECLR_DELEGATE_CALLTYPE* MergeJsonFn)(const char*, int, const char*, int, void*, int);
typedef int(CORECLR_DELEGATE_CALLTYPE* ResolveJsonFn)(const char*, int, const char*, int, void*, int);
typedef void(CORECLR_DELEGATE_CALLTYPE* SetRefContextFn)(const char*, int);
typedef int(CORECLR_DELEGATE_CALLTYPE* TextRefsFn)(const char*, int, void*, int);
typedef int(CORECLR_DELEGATE_CALLTYPE* RemapRefsFn)(const char*, int, const char*, int, void*, int);
typedef int(CORECLR_DELEGATE_CALLTYPE* ClearWorldMirrorFn)(uint32_t);

void* PropertySceneExtension::serializeProperties = nullptr;
void* PropertySceneExtension::applyProperties = nullptr;
void* PropertySceneExtension::drawProperties = nullptr;
void* PropertySceneExtension::hasProperty = nullptr;
void* PropertySceneExtension::defaultPropertyJson = nullptr;
void* PropertySceneExtension::serializeKeys = nullptr;
void* PropertySceneExtension::jsonKeys = nullptr;
void* PropertySceneExtension::mergeJson = nullptr;
void* PropertySceneExtension::resolveJson = nullptr;
void* PropertySceneExtension::setRefContext = nullptr;
void* PropertySceneExtension::textRefs = nullptr;
void* PropertySceneExtension::remapRefs = nullptr;
void* PropertySceneExtension::clearWorldMirror = nullptr;
PropertySceneExtension::ChangeFunc PropertySceneExtension::changeCallback = nullptr;
PropertySceneExtension::RevertFunc PropertySceneExtension::revertCallback = nullptr;
PropertySceneExtension::AuthoredFunc PropertySceneExtension::authoredCallback = nullptr;
bool PropertySceneExtension::registered = false;
Util::StringAtom PropertySceneExtension::extensionName;
Util::Array<char> PropertySceneExtension::buffer;
Util::Array<Util::String> PropertySceneExtension::names;

//------------------------------------------------------------------------------
/**
    The extension is registered by the feature unit, which is what puts the hook in place before the
    plugin loads and what keeps the scene formats from knowing anything about scripting.
*/
void
PropertySceneExtension::Register(Scripting::NSharpServer* server, Scripting::AssemblyId assemblyId)
{
    if (server == nullptr || assemblyId == Scripting::AssemblyId::Invalid())
        return;

    PropertySceneExtension::serializeProperties =
        server->GetUnmanagedFuncPointer(assemblyId, "NebulaEngine.AppEntry::SerializeProperties()");
    PropertySceneExtension::applyProperties =
        server->GetUnmanagedFuncPointer(assemblyId, "NebulaEngine.AppEntry::ApplyProperties()");

    PropertySceneExtension::drawProperties =
        server->GetUnmanagedFuncPointer(assemblyId, "NebulaEngine.AppEntry::DrawProperties()");
    PropertySceneExtension::hasProperty =
        server->GetUnmanagedFuncPointer(assemblyId, "NebulaEngine.AppEntry::HasProperty()");
    PropertySceneExtension::defaultPropertyJson =
        server->GetUnmanagedFuncPointer(assemblyId, "NebulaEngine.AppEntry::DefaultPropertyJson()");
    PropertySceneExtension::serializeKeys =
        server->GetUnmanagedFuncPointer(assemblyId, "NebulaEngine.AppEntry::SerializeKeys()");
    PropertySceneExtension::jsonKeys =
        server->GetUnmanagedFuncPointer(assemblyId, "NebulaEngine.AppEntry::JsonKeys()");
    PropertySceneExtension::mergeJson =
        server->GetUnmanagedFuncPointer(assemblyId, "NebulaEngine.AppEntry::MergeJson()");
    PropertySceneExtension::resolveJson =
        server->GetUnmanagedFuncPointer(assemblyId, "NebulaEngine.AppEntry::ResolveJson()");
    PropertySceneExtension::setRefContext =
        server->GetUnmanagedFuncPointer(assemblyId, "NebulaEngine.AppEntry::SetRefContext()");
    PropertySceneExtension::textRefs =
        server->GetUnmanagedFuncPointer(assemblyId, "NebulaEngine.AppEntry::TextRefs()");
    PropertySceneExtension::remapRefs =
        server->GetUnmanagedFuncPointer(assemblyId, "NebulaEngine.AppEntry::RemapRefs()");
    PropertySceneExtension::clearWorldMirror =
        server->GetUnmanagedFuncPointer(assemblyId, "NebulaEngine.AppEntry::ClearWorldMirror()");

    if (PropertySceneExtension::registered)
        return;

    Game::SceneExtension extension;
    extension.name = Util::StringAtom("properties");
    PropertySceneExtension::extensionName = extension.name;
    extension.capture = &PropertySceneExtension::Capture;
    extension.apply = &PropertySceneExtension::Apply;
    extension.captureKeys = &PropertySceneExtension::CaptureKeys;
    extension.keys = &PropertySceneExtension::TextKeys;
    extension.merge = &PropertySceneExtension::Merge;
    extension.resolve = &PropertySceneExtension::Resolve;
    extension.refContext = &PropertySceneExtension::SetRefContext;
    extension.refs = &PropertySceneExtension::TextRefs;
    extension.remap = &PropertySceneExtension::Remap;
    extension.clearMirror = &PropertySceneExtension::ClearMirror;

    Game::SceneExtensionRegistry::Register(extension);
    PropertySceneExtension::registered = true;
}

//------------------------------------------------------------------------------
/**
    An editor attaches itself here. A build that has no editor leaves the callback null, and the managed
    write path is a no-op for that build.
*/
void
PropertySceneExtension::SetChangeCallback(ChangeFunc func)
{
    PropertySceneExtension::changeCallback = func;
}

//------------------------------------------------------------------------------
/**
    An editor attaches itself here. A build that has no editor leaves the callback null, and the managed
    press is a no-op for that build.
*/
void
PropertySceneExtension::SetRevertCallback(RevertFunc func)
{
    PropertySceneExtension::revertCallback = func;
}

//------------------------------------------------------------------------------
/**
    An editor attaches itself here. A build that has no editor leaves the callback null, and the managed
    row is a no-op for that build.
*/
void
PropertySceneExtension::SetAuthoredCallback(AuthoredFunc func)
{
    PropertySceneExtension::authoredCallback = func;
}

//------------------------------------------------------------------------------
/**
*/
Util::StringAtom
PropertySceneExtension::ExtensionName()
{
    return PropertySceneExtension::extensionName;
}

//------------------------------------------------------------------------------
/**
    The json for one entity. The managed side writes into the buffer this owns and answers with the
    length it needs when the buffer was too small, which is what makes the call be made again with a
    bigger one.
*/
void
PropertySceneExtension::Capture(Game::Entity entity, Util::String& out)
{
    if (PropertySceneExtension::serializeProperties == nullptr)
        return;

    SerializePropertiesFn fn = (SerializePropertiesFn)PropertySceneExtension::serializeProperties;

    if (PropertySceneExtension::buffer.Size() == 0)
        PropertySceneExtension::buffer.Resize(1024);

    for (;;)
    {
        int written = fn(uint64_t(entity), PropertySceneExtension::buffer.Begin(), (int)PropertySceneExtension::buffer.Size());
        if (written <= 0)
            return;

        if (written <= (int)PropertySceneExtension::buffer.Size())
        {
            out.Set(PropertySceneExtension::buffer.Begin(), (SizeT)written);
            return;
        }

        PropertySceneExtension::buffer.Resize((SizeT)written);
    }
}

//------------------------------------------------------------------------------
/**
    One entity, put back from the json the file carried for it.
*/
void
PropertySceneExtension::Apply(Game::Entity entity, const char* json)
{
    if (PropertySceneExtension::applyProperties == nullptr || json == nullptr)
        return;

    ApplyPropertiesFn fn = (ApplyPropertiesFn)PropertySceneExtension::applyProperties;
    fn(uint64_t(entity), json, (int)Util::String::StrLen(json));
}

//------------------------------------------------------------------------------
/**
    The text for one entity with only the keys it authored. The keys are joined here rather than passed as an
    array, because the managed side cannot read this side's containers, and the same buffer pattern as the
    entity capture is what makes the length come back right when the buffer was too small.
*/
void
PropertySceneExtension::CaptureKeys(Game::Entity entity, const Util::Array<Util::String>& keys, Util::String& out)
{
    if (PropertySceneExtension::serializeKeys == nullptr)
        return;

    SerializeKeysFn fn = (SerializeKeysFn)PropertySceneExtension::serializeKeys;

    Util::String joined;
    for (IndexT i = 0; i < keys.Size(); i++)
    {
        if (i > 0)
            joined += "\n";
        joined += keys[i];
    }

    if (PropertySceneExtension::buffer.Size() == 0)
        PropertySceneExtension::buffer.Resize(1024);

    for (;;)
    {
        int written = fn(uint64_t(entity), joined.AsCharPtr(), (int)Util::String::StrLen(joined.AsCharPtr()),
            PropertySceneExtension::buffer.Begin(), (int)PropertySceneExtension::buffer.Size());
        if (written <= 0)
            return;

        if (written <= (int)PropertySceneExtension::buffer.Size())
        {
            out.Set(PropertySceneExtension::buffer.Begin(), (SizeT)written);
            return;
        }

        PropertySceneExtension::buffer.Resize((SizeT)written);
    }
}

//------------------------------------------------------------------------------
/**
    The keys a text carries, as the paths this extension names them by. This is the only thing the scene
    formats can know about a text they cannot read, and it is what tells an authored field from one the
    entity accepts from its prefab.
*/
void
PropertySceneExtension::TextKeys(const char* text, Util::Array<Util::String>& out)
{
    if (PropertySceneExtension::jsonKeys == nullptr || text == nullptr)
        return;

    JsonKeysFn fn = (JsonKeysFn)PropertySceneExtension::jsonKeys;

    if (PropertySceneExtension::buffer.Size() == 0)
        PropertySceneExtension::buffer.Resize(1024);

    int textLen = (int)Util::String::StrLen(text);

    for (;;)
    {
        int written = fn(text, textLen, PropertySceneExtension::buffer.Begin(), (int)PropertySceneExtension::buffer.Size());
        if (written <= 0)
            return;

        if (written <= (int)PropertySceneExtension::buffer.Size())
        {
            // The names come back as one block, separated by a newline. The buffer is this side's own, so
            // the strings have to be copied out of it before it is used for anything else
            const char* begin = PropertySceneExtension::buffer.Begin();
            const char* end = begin + written;
            const char* pos = begin;
            while (pos < end)
            {
                const char* stop = pos;
                while (stop < end && *stop != '\n')
                    stop++;

                Util::String name;
                name.Set(pos, (SizeT)(stop - pos));
                if (!name.IsEmpty())
                    out.Append(name);

                pos = stop + 1;
            }
            return;
        }

        PropertySceneExtension::buffer.Resize((SizeT)written);
    }
}

//------------------------------------------------------------------------------
/**
    What the base text gives when the keys the other text carries are put over it. The formats compose the
    text without reading it, which is what keeps a merge from needing to know what a managed property is.
*/
void
PropertySceneExtension::Merge(const char* base, const char* over, Util::String& out)
{
    if (PropertySceneExtension::mergeJson == nullptr)
        return;

    MergeJsonFn fn = (MergeJsonFn)PropertySceneExtension::mergeJson;

    if (PropertySceneExtension::buffer.Size() == 0)
        PropertySceneExtension::buffer.Resize(1024);

    int baseLen = base == nullptr ? 0 : (int)Util::String::StrLen(base);
    int overLen = over == nullptr ? 0 : (int)Util::String::StrLen(over);

    for (;;)
    {
        int written = fn(base, baseLen, over, overLen,
            PropertySceneExtension::buffer.Begin(), (int)PropertySceneExtension::buffer.Size());
        if (written <= 0)
            return;

        if (written <= (int)PropertySceneExtension::buffer.Size())
        {
            out.Set(PropertySceneExtension::buffer.Begin(), (SizeT)written);
            return;
        }

        PropertySceneExtension::buffer.Resize((SizeT)written);
    }
}

//------------------------------------------------------------------------------
/**
    The text for the named keys, each value read from the base text, or the field's default when the base has
    nothing. This is what a revert to the prefab writes, and the same buffer pattern as the merge is what makes
    the length come back right when the buffer was too small.
*/
void
PropertySceneExtension::Resolve(const char* base, const Util::Array<Util::String>& keys, Util::String& out)
{
    if (PropertySceneExtension::resolveJson == nullptr || keys.IsEmpty())
        return;

    ResolveJsonFn fn = (ResolveJsonFn)PropertySceneExtension::resolveJson;

    Util::String joined;
    for (IndexT i = 0; i < keys.Size(); i++)
    {
        if (i > 0)
            joined += "\n";
        joined += keys[i];
    }

    if (PropertySceneExtension::buffer.Size() == 0)
        PropertySceneExtension::buffer.Resize(1024);

    int baseLen = base == nullptr ? 0 : (int)Util::String::StrLen(base);
    int keysLen = (int)Util::String::StrLen(joined.AsCharPtr());

    for (;;)
    {
        int written = fn(base, baseLen, joined.AsCharPtr(), keysLen,
            PropertySceneExtension::buffer.Begin(), (int)PropertySceneExtension::buffer.Size());
        if (written <= 0)
            return;

        if (written <= (int)PropertySceneExtension::buffer.Size())
        {
            out.Set(PropertySceneExtension::buffer.Begin(), (SizeT)written);
            return;
        }

        PropertySceneExtension::buffer.Resize((SizeT)written);
    }
}

//------------------------------------------------------------------------------
/**
    The file's guid map, as "guid:entityId" pairs. The formats cannot resolve what a text names, because they
    do not read it, so this is how the map gets to the side that does. It is only valid for the duration of
    the call that sets it.
*/
void
PropertySceneExtension::SetRefContext(const char* pairs)
{
    if (PropertySceneExtension::setRefContext == nullptr)
        return;

    SetRefContextFn fn = (SetRefContextFn)PropertySceneExtension::setRefContext;
    fn(pairs, pairs == nullptr ? 0 : (int)Util::String::StrLen(pairs));
}

//------------------------------------------------------------------------------
/**
    The entity references a text names. The managed side answers them as "path\tguid" lines, because this side
    cannot read the text, and the buffer is the only thing that comes back across the boundary. The strings
    have to be copied out of the buffer before it is used for anything else.
*/
void
PropertySceneExtension::TextRefs(const char* text, Util::Array<Game::TextRef>& out)
{
    if (PropertySceneExtension::textRefs == nullptr)
        return;

    TextRefsFn fn = (TextRefsFn)PropertySceneExtension::textRefs;

    if (PropertySceneExtension::buffer.Size() == 0)
        PropertySceneExtension::buffer.Resize(1024);

    int textLen = text == nullptr ? 0 : (int)Util::String::StrLen(text);

    for (;;)
    {
        int written = fn(text, textLen, PropertySceneExtension::buffer.Begin(), (int)PropertySceneExtension::buffer.Size());
        if (written <= 0)
            return;

        if (written <= (int)PropertySceneExtension::buffer.Size())
        {
            const char* begin = PropertySceneExtension::buffer.Begin();
            const char* end = begin + written;
            const char* pos = begin;
            while (pos < end)
            {
                const char* stop = pos;
                while (stop < end && *stop != '\n')
                    stop++;

                const char* split = pos;
                while (split < stop && *split != '\t')
                    split++;

                if (split == stop)
                {
                    pos = stop + 1;
                    continue;
                }

                Util::String path;
                path.Set(pos, (SizeT)(split - pos));

                Util::String guid;
                guid.Set(split + 1, (SizeT)(stop - split - 1));

                Game::TextRef ref;
                ref.path = path;
                if (!guid.IsEmpty())
                    ref.guid = Util::Guid::FromString(guid);

                if (!ref.path.IsEmpty())
                    out.Append(ref);

                pos = stop + 1;
            }
            return;
        }

        PropertySceneExtension::buffer.Resize((SizeT)written);
    }
}

//------------------------------------------------------------------------------
/**
    The text with the named paths' references put as the given guids. The same buffer pattern as the merge is
    what makes the length come back right when the buffer was too small.
*/
void
PropertySceneExtension::Remap(const char* text, const char* pairs, Util::String& out)
{
    if (PropertySceneExtension::remapRefs == nullptr)
        return;

    RemapRefsFn fn = (RemapRefsFn)PropertySceneExtension::remapRefs;

    if (PropertySceneExtension::buffer.Size() == 0)
        PropertySceneExtension::buffer.Resize(1024);

    int textLen = text == nullptr ? 0 : (int)Util::String::StrLen(text);
    int pairsLen = pairs == nullptr ? 0 : (int)Util::String::StrLen(pairs);

    for (;;)
    {
        int written = fn(text, textLen, pairs, pairsLen,
            PropertySceneExtension::buffer.Begin(), (int)PropertySceneExtension::buffer.Size());
        if (written <= 0)
            return;

        if (written <= (int)PropertySceneExtension::buffer.Size())
        {
            out.Set(PropertySceneExtension::buffer.Begin(), (SizeT)written);
            return;
        }

        PropertySceneExtension::buffer.Resize((SizeT)written);
    }
}

//------------------------------------------------------------------------------
/**
    The mirror this extension keeps of a world, dropped. The formats cannot know which world an extension
    mirrors, so this is how a build that empties and refills a world tells this side that the mirror has to
    go with the content it had.
*/
void
PropertySceneExtension::ClearMirror(uint32_t worldId)
{
    if (PropertySceneExtension::clearWorldMirror == nullptr)
        return;

    ClearWorldMirrorFn fn = (ClearWorldMirrorFn)PropertySceneExtension::clearWorldMirror;
    fn(worldId);
}

//------------------------------------------------------------------------------
/**
    The property section. The managed side draws through the editor's surface, so this has to be called from
    inside the editor's frame, and it does nothing when the entry point could not be resolved.
*/
void
PropertySceneExtension::Draw(Game::Entity entity)
{
    if (PropertySceneExtension::drawProperties == nullptr)
        return;

    DrawPropertiesFn fn = (DrawPropertiesFn)PropertySceneExtension::drawProperties;
    fn(uint64_t(entity));
}

//------------------------------------------------------------------------------
/**
    The change the managed write path reported. The managed side does not write anything itself: it works
    out the text before and after and hands both here, and the callback is what runs the change through a
    command. Without a callback there is nothing to record, which is what makes a game build a no-op.

    The path is the key inside the text the change is about. A path with no field is the whole property,
    which is what an add and a removal report.
*/
void
PropertySceneExtension::RecordChange(Game::Entity entity, const char* path, const char* oldText, const char* newText)
{
    if (PropertySceneExtension::changeCallback == nullptr)
        return;

    PropertySceneExtension::changeCallback(uint64_t(entity), path, oldText, newText);
}

//------------------------------------------------------------------------------
/**
    The key the managed side pressed the override marker on. The managed side cannot know what a press means, so
    it only says which key it was, and the callback is what builds the revert. Without a callback there is
    nothing to do, which is what makes a game build a no-op.
*/
void
PropertySceneExtension::RequestRevert(Game::Entity entity, const char* path)
{
    if (PropertySceneExtension::revertCallback == nullptr)
        return;

    PropertySceneExtension::revertCallback(uint64_t(entity), path);
}

//------------------------------------------------------------------------------
/**
    Whether the editor's marker says this entity authored the path. The marker is the editor's own and this side
    cannot read it, so a row asks. Without a callback nothing is authored, which is what makes a game build a
    no-op.
*/
bool
PropertySceneExtension::IsAuthored(Game::Entity entity, const char* path)
{
    if (PropertySceneExtension::authoredCallback == nullptr)
        return false;

    return PropertySceneExtension::authoredCallback(uint64_t(entity), path);
}

//------------------------------------------------------------------------------
/**
    One of the names the editor's dropdown lists. The panel has no way to read the managed registry, so the
    managed side mirrors it here.
*/
void
PropertySceneExtension::AddPropertyName(const char* propertyName)
{
    if (propertyName == nullptr)
        return;

    PropertySceneExtension::names.Append(Util::String(propertyName));
}

//------------------------------------------------------------------------------
/**
*/
void
PropertySceneExtension::ClearPropertyNames()
{
    PropertySceneExtension::names.Clear();
}

//------------------------------------------------------------------------------
/**
*/
const Util::Array<Util::String>&
PropertySceneExtension::PropertyNames()
{
    return PropertySceneExtension::names;
}

//------------------------------------------------------------------------------
/**
    Whether the entity has the property. This is what makes a dropdown row read as already added, the same way
    a component that is already on the entity does.
*/
bool
PropertySceneExtension::HasProperty(Game::Entity entity, const char* propertyName)
{
    if (PropertySceneExtension::hasProperty == nullptr || propertyName == nullptr)
        return false;

    HasPropertyFn fn = (HasPropertyFn)PropertySceneExtension::hasProperty;
    return fn(uint64_t(entity), propertyName, (int)Util::String::StrLen(propertyName)) != 0;
}

//------------------------------------------------------------------------------
/**
    The text a default instance of the property produces, which is what an add writes. Same buffer as the
    capture, because the managed side writes into it directly and nothing here is reentrant.
*/
void
PropertySceneExtension::DefaultPropertyJson(const char* propertyName, Util::String& out)
{
    if (PropertySceneExtension::defaultPropertyJson == nullptr || propertyName == nullptr)
        return;

    DefaultPropertyJsonFn fn = (DefaultPropertyJsonFn)PropertySceneExtension::defaultPropertyJson;

    if (PropertySceneExtension::buffer.Size() == 0)
        PropertySceneExtension::buffer.Resize(1024);

    int nameLen = (int)Util::String::StrLen(propertyName);

    for (;;)
    {
        int written = fn(propertyName, nameLen, PropertySceneExtension::buffer.Begin(), (int)PropertySceneExtension::buffer.Size());
        if (written <= 0)
            return;

        if (written <= (int)PropertySceneExtension::buffer.Size())
        {
            out.Set(PropertySceneExtension::buffer.Begin(), (SizeT)written);
            return;
        }

        PropertySceneExtension::buffer.Resize((SizeT)written);
    }
}

} // namespace Scripting
//------------------------------------------------------------------------------
