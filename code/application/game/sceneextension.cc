//------------------------------------------------------------------------------
//  @file sceneextension.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "game/sceneextension.h"

namespace Game
{

SceneExtensionRegistry* SceneExtensionRegistry::Singleton = nullptr;

//------------------------------------------------------------------------------
/**
    The registry's constructor is called by the Instance() method, and nobody else.
*/
SceneExtensionRegistry*
SceneExtensionRegistry::Instance()
{
    if (nullptr == Singleton)
    {
        Singleton = new SceneExtensionRegistry;
        n_assert(nullptr != Singleton);
    }
    return Singleton;
}

//------------------------------------------------------------------------------
/**
    This static method is used to destroy the registry object and should be called right before the
    main function exits. It will make sure that no accidental memory leaks are reported by the debug
    heap.
*/
void
SceneExtensionRegistry::Destroy()
{
    if (nullptr != Singleton)
    {
        delete Singleton;
        Singleton = nullptr;
    }
}

//------------------------------------------------------------------------------
/**
*/
SceneExtensionRegistry::SceneExtensionRegistry()
{
    // empty
}

//------------------------------------------------------------------------------
/**
*/
SceneExtensionRegistry::~SceneExtensionRegistry()
{
    // empty
}

//------------------------------------------------------------------------------
/**
    An extension is registered by name, and the name is what a file carries, so two extensions cannot
    share one. The order they are registered in is the order the formats write them in, which is what
    keeps a saved scene from moving its extension nodes between builds.
*/
void
SceneExtensionRegistry::Register(const SceneExtension& extension)
{
    SceneExtensionRegistry* reg = Instance();

    if (reg->byName.Contains(extension.name))
    {
        n_error("Tried to register scene extension '%s': Cannot register two extensions with same name!",
            extension.name.Value());
        return;
    }

    reg->byName.Add(extension.name, (IndexT)reg->extensions.Size());
    reg->extensions.Append(extension);
}

//------------------------------------------------------------------------------
/**
*/
const SceneExtension*
SceneExtensionRegistry::GetExtension(Util::StringAtom name)
{
    SceneExtensionRegistry* reg = Instance();

    IndexT index = reg->byName.FindIndex(name);
    if (index == InvalidIndex)
        return nullptr;

    return &reg->extensions[index];
}

//------------------------------------------------------------------------------
/**
*/
const Util::Array<SceneExtension>&
SceneExtensionRegistry::GetAllExtensions()
{
    return Instance()->extensions;
}

} // namespace Game
//------------------------------------------------------------------------------
