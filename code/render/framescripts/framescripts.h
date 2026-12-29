#pragma once
//------------------------------------------------------------------------------
/**
    Include file for frame scripts

    @copyright
    (C) 2024 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "coregraphics/commandbuffer.h"
#include "graphics/graphicsentity.h"
#include "materials/gpulang/materialtemplatesgpulang.h"

namespace Frame
{

struct TextureExport
{
    uint index;
    CoreGraphics::TextureId tex;
    CoreGraphics::PipelineStage stage;
};

struct TextureImport
{
    CoreGraphics::TextureId tex;
    CoreGraphics::PipelineStage stage = CoreGraphics::PipelineStage::AllShadersRead;

    explicit TextureImport(const CoreGraphics::TextureId id)
    {
        this->tex = id;
    }

    static TextureImport FromExport(const TextureExport& exp)
    {
        auto ret = TextureImport(exp.tex);
        ret.stage = exp.stage;
        return ret;
    }
};

/// Draw what an observer sees. A shadow observer also passes which of the shadow views it draws to
void DrawBatch(const CoreGraphics::CmdBufferId cmdBuf, MaterialTemplatesGPULang::BatchGroup batch, const Graphics::GraphicsEntityId id, const IndexT bufferIndex, const uint32_t shadowViewIndex = 0);

} // namespace Frame
