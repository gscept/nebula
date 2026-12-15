#pragma once
//------------------------------------------------------------------------------
/**
    Physics::DebugUI

    @copyright
    (C) 2020-2026 Individual contributors, see AUTHORS file
*/
#include "util/color.h"

namespace Physics
{

void EnableDebugDrawing(bool enabled);

void RenderUI(Math::mat4 const& cameraViewTransform);

void RenderMaterialsUI();

void DrawPhysicsDebug();

}