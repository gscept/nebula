#pragma once
//------------------------------------------------------------------------------
/**
    @file particlewidgets.h

    The fields the particle editor edits an emitter with: ranges a value is picked from, vectors,
    and curves.

    Each field changes the value it is given while it is dragged and returns true when it did. It
    does not make an undoable change, the document does that once nothing is being dragged.

    A curve is edited on a canvas over its 0..1 time: a key is dragged to move it, a double click on
    the canvas adds one, and a right click on a key picks how the curve goes on from it, or removes
    it. The key last clicked is shown with its numbers below, to type them in. A curve without keys
    has the value the field is told it has, which the canvas shows as a dashed line.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#if WITH_NEBULA_EDITOR
#include "nflatbuffer/nebula_flat.h"
#include "flat/render/particleresource.h"
#include "math/vec2.h"
#include "math/vec3.h"
#include <memory>

namespace GraphicsFeature
{

/// the range a value is picked from for each particle, between two numbers
bool ParticleRangeField(const char* label, Render::ParticleRange& range, float speed, float min, float max, const char* format = "%.2f");
/// the range of a sprite's size, the height follows the width when uniform is set
bool ParticleSizeField(const char* label, Render::ParticleRange2& range, bool uniform);
/// the range of a particle's color
bool ParticleColorField(const char* label, Render::ParticleColorRange& range);
/// a vector
bool ParticleVec3Field(const char* label, Math::vec3& value, float speed);
/// a two component vector
bool ParticleVec2Field(const char* label, Math::vec2& value, float speed);

/// what a curve field remembers between frames: the key picked and the values the canvas spans
struct ParticleCurveView
{
    IndexT selected = InvalidIndex;
    IndexT dragging = InvalidIndex;
    float low = 0.0f;
    float high = 1.0f;
    bool fitted = false;
};

/// a curve. A missing curve is made when a key is added. The default is the value without keys
bool ParticleCurveField(const char* label, std::unique_ptr<Render::ParticleCurveT>& curve, float defaultValue, ParticleCurveView& view);
/// the four color curves over life, with a bar of the color they make
bool ParticleColorCurvesField(
    const char* label,
    std::unique_ptr<Render::ParticleCurveT>& red,
    std::unique_ptr<Render::ParticleCurveT>& green,
    std::unique_ptr<Render::ParticleCurveT>& blue,
    std::unique_ptr<Render::ParticleCurveT>& alpha,
    ParticleCurveView views[4]);

} // namespace GraphicsFeature
#endif // WITH_NEBULA_EDITOR
