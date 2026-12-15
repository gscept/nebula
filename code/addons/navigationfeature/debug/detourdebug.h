#pragma once
//------------------------------------------------------------------------------
/**
    @struct Navigation::DebugDraw

    Recast and Detour draw their own shapes through duDebugDraw. This puts them on the debug draw
    interface (Debug::)

    @copyright
    (C) 2022 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "DebugDraw.h"
#include "debug/debugdraw.h"
#include "math/vec3.h"
#include "math/vec4.h"
#include "util/array.h"

namespace Navigation
{

struct DebugDraw : public duDebugDraw
{
DebugDraw();
virtual ~DebugDraw(){}

virtual void depthMask(bool state);

virtual void texture(bool state){}

/// color of an area, from the area table
unsigned int areaToCol(unsigned int area) override;

/// Begin drawing primitives.
///  @param prim [in] primitive type to draw, one of rcDebugDrawPrimitives.
///  @param size [in] size of a primitive, applies to point size and line width only.
virtual void begin(duDebugDrawPrimitives prim, float size = 1.0f) ;

/// Submit a vertex
///  @param pos [in] position of the verts.
///  @param color [in] color of the verts.
virtual void vertex(const float* pos, unsigned int color) ;

/// Submit a vertex
///  @param x,y,z [in] position of the verts.
///  @param color [in] color of the verts.
virtual void vertex(const float x, const float y, const float z, unsigned int color) ;

/// Submit a vertex
///  @param pos [in] position of the verts.
///  @param color [in] color of the verts.
virtual void vertex(const float* pos, unsigned int color, const float* uv) ;

/// Submit a vertex
///  @param x,y,z [in] position of the verts.
///  @param color [in] color of the verts.
virtual void vertex(const float x, const float y, const float z, unsigned int color, const float u, const float v) ;

/// End drawing primitives.
virtual void end() ;

private:
	struct Vertex
	{
		Math::vec3 pos;
		Math::vec4 color;
	};

	duDebugDrawPrimitives current;
	Util::Array<Vertex> points;
	uint32_t flag;

};

}
