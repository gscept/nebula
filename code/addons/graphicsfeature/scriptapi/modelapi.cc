//------------------------------------------------------------------------------
//  modelapi.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "modelapi.h"
#include "game/world.h"
#include "graphicsfeature/components/model.h"
#include "models/modelcontext.h"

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
    if (world == nullptr || !world->IsValid(e) || !world->HasComponent<Model>(e))
    {
        return false;
    }
    const Graphics::GraphicsEntityId id = (Graphics::GraphicsEntityId)world->GetComponent<Model>(e).graphicsEntityId;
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

} // namespace ScriptApi
} // namespace GraphicsFeature
