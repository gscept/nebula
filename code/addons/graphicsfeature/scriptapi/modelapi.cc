//------------------------------------------------------------------------------
//  modelapi.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "modelapi.h"
#include "game/world.h"
#include "graphicsfeature/components/model.h"
#include "models/modelcontext.h"
#include "characters/charactercontext.h"
#include "characters/skeleton.h"
#include "models/nodes/shaderstatenode.h"
#include "resources/resourceserver.h"
#include "materials/material.h"
#include "io/path.h"
#include "io/ioserver.h"
#include "io/uri.h"
#include "util/dictionary.h"

namespace GraphicsFeature
{
namespace ScriptApi
{

//------------------------------------------------------------------------------
/**
    A hidden model keeps its node instances, it only leaves every stage, so the views' visibility skips it
*/
bool
Model_SetVisible(uint64_t entity, bool visible)
{
    const Game::Entity e = Game::Entity::FromId(entity);
    Game::World* world = Game::GetWorld(e.world);
    if (world == nullptr || !world->IsValid(e) || !world->HasComponent<ModelRuntime>(e))
    {
        return false;
    }
    const Graphics::GraphicsEntityId id = (Graphics::GraphicsEntityId)world->GetComponent<ModelRuntime>(e).graphicsEntityId;
    if (id == Graphics::InvalidGraphicsEntityId || !Models::ModelContext::IsEntityRegistered(id))
    {
        return false;
    }
    Models::NodeInstanceRange range;
    Graphics::StageMask stages;
    if (!Models::ModelContext::GetModelRenderableRangeAndStageMask(id, range, stages) || range.end == range.begin)
    {
        return false;
    }
    const Graphics::StageMask wanted = visible ? (Graphics::PRIMARY_STAGE_MASK | Graphics::SHADOW_STAGE_MASK) : 0;
    if (stages != wanted)
    {
        Models::ModelContext::SetStageMask(id, wanted);
    }
    return true;
}

//------------------------------------------------------------------------------
/**
    The variant of a material is the material's own resource with the suffix on its file name: the URN
    test:Mat_Ball:mat with "_c3" is test:Mat_Ball_c3:mat, and a resource path gets it before its
    extension, mat:Units/Unit_Archer.mat with "_team0" is mat:Units/Unit_Archer_team0.mat. Variants are loaded
    once, on first use, and kept: a game swaps between few of them, for many entities.
*/
static Materials::MaterialId
MaterialVariant(const Resources::ResourceName& original, const char* suffix)
{
    static Util::Dictionary<Util::StringAtom, Materials::MaterialId> variants;

    Util::String name = original.Value();
    IO::URI file = IO::URI(name);
    const IO::Path urn = IO::Path::Parse(name);
    if (urn.IsFile())
    {
        const IO::Path variant = IO::Path::File(urn.GetFolder(), urn.GetFile() + (suffix != nullptr ? suffix : ""), urn.GetType());
        name = variant.AsString();
        file = variant.ExportURI();
    }
    else if (suffix != nullptr && suffix[0] != 0)
    {
        const Util::String ext = name.GetFileExtension();
        if (ext.IsEmpty())
        {
            name.Append(suffix);
        }
        else
        {
            name.StripFileExtension();
            name.Append(suffix);
            name.Append(".");
            name.Append(ext);
        }
        file = IO::URI(name);
    }
    const Util::StringAtom key = name;
    const IndexT found = variants.FindIndex(key);
    if (found != InvalidIndex)
    {
        return variants.ValueAtIndex(found);
    }

    Materials::MaterialId id = Materials::InvalidMaterialId;
    if (IO::FileExists(file))
    {
        id = Resources::CreateResource(key, "scriptapi", nullptr, nullptr, { .immediate = true });
    }
    variants.Add(key, id);
    return id;
}

//------------------------------------------------------------------------------
/**
    Every node is compared by the material its model node loaded, not the one it draws now, so variants can be
    swapped back and forth and an empty suffix goes back to the model's own materials
*/
int
Model_SetMaterialVariant(uint64_t entity, const char* suffix)
{
    const Game::Entity e = Game::Entity::FromId(entity);
    Game::World* world = Game::GetWorld(e.world);
    if (world == nullptr || !world->IsValid(e) || !world->HasComponent<ModelRuntime>(e))
    {
        return -1;
    }
    const Graphics::GraphicsEntityId id = (Graphics::GraphicsEntityId)world->GetComponent<ModelRuntime>(e).graphicsEntityId;
    if (id == Graphics::InvalidGraphicsEntityId || !Models::ModelContext::IsEntityRegistered(id) || !Models::ModelContext::IsLoaded(id))
    {
        return -1;
    }
    Models::NodeInstanceRange range;
    Graphics::StageMask stages;
    if (!Models::ModelContext::GetModelRenderableRangeAndStageMask(id, range, stages) || range.end == range.begin)
    {
        return -1;
    }

    const Models::ModelContext::ModelInstance::Renderable& renderables = Models::ModelContext::GetModelRenderables();
    int changed = 0;
    for (uint32_t i = range.begin; i < range.end; i++)
    {
        const Models::ModelNode* node = renderables.nodes[i];
        if (node == nullptr)
        {
            continue;
        }
        const Materials::MaterialId own = static_cast<const Models::ShaderStateNode*>(node)->GetMaterial();
        if (own == Materials::InvalidMaterialId)
        {
            continue;
        }
        const Materials::MaterialId wanted = MaterialVariant(Materials::MaterialGetName(own), suffix);
        if (wanted == Materials::InvalidMaterialId)
        {
            continue;
        }
        if (renderables.nodeMaterials[i] != wanted)
        {
            Models::ModelContext::ChangeMaterial(id, (IndexT)(i - range.begin), wanted);
        }
        changed++;
    }
    return changed;
}

//------------------------------------------------------------------------------
/**
    The scaled palette is the joints in model space, before the inverse bind pose, which is where an attachment
    goes: a sword at the hand joint is placed by that joint's matrix. It stays in model space, relative to the
    entity, so a child entity (Game::HTransform) can take it as its local transform and move with the entity
    without waiting for the model's transform to catch up
*/
bool
Model_GetJointTransform(uint64_t entity, const char* joint, float* out)
{
    const Game::Entity e = Game::Entity::FromId(entity);
    Game::World* world = Game::GetWorld(e.world);
    if (world == nullptr || joint == nullptr || out == nullptr || !world->IsValid(e) || !world->HasComponent<ModelRuntime>(e))
    {
        return false;
    }
    const Graphics::GraphicsEntityId id = (Graphics::GraphicsEntityId)world->GetComponent<ModelRuntime>(e).graphicsEntityId;
    if (id == Graphics::InvalidGraphicsEntityId || !Characters::CharacterContext::IsEntityRegistered(id))
    {
        return false;
    }
    const Characters::SkeletonId skeleton = Characters::CharacterContext::GetSkeleton(id);
    if (skeleton == Characters::InvalidSkeletonId)
    {
        return false;
    }
    const IndexT index = Characters::SkeletonGetJointIndex(skeleton, joint);
    const Util::FixedArray<Math::mat4>& joints = Characters::CharacterContext::GetJointTransforms(id);
    if (index == InvalidIndex || index >= joints.Size())
    {
        return false;
    }
    joints[index].storeu(out);
    return true;
}

} // namespace ScriptApi
} // namespace GraphicsFeature
