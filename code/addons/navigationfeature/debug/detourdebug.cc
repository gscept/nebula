//------------------------------------------------------------------------------
//  detourdebug.cc
//  @copyright (C) 2022 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "detourdebug.h"
#include "math/mat4.h"
#include "navigationfeature/navigationfeatureunit.h"

using namespace Math;
namespace Navigation
{

//------------------------------------------------------------------------------
/**
*/

DebugDraw::DebugDraw() : current(duDebugDrawPrimitives::DU_DRAW_POINTS), flag(Debug::DrawFlag_CheckDepth)
{
	// empty
}

//------------------------------------------------------------------------------
/**
*/
unsigned int
DebugDraw::areaToCol(unsigned int area)
{
    const Math::vec4 color = NavigationFeature::GetAreaTable().GetColor((unsigned char)area);
    return duRGBA((int)(color.x * 255.0f), (int)(color.y * 255.0f), (int)(color.z * 255.0f), 255);
}

//------------------------------------------------------------------------------
/**
*/
void
DebugDraw::depthMask(bool state)
{
	if (state)
	{
		this->flag = Debug::DrawFlag_CheckDepth;
	}
	else
	{
		this->flag = Debug::DrawFlag_AlwaysOnTop;
	}
}

//------------------------------------------------------------------------------
/**
*/
void 
DebugDraw::begin(duDebugDrawPrimitives prim, float size)
{
	points.Clear();
	current =  prim;
}

//------------------------------------------------------------------------------
/**
*/
void 
DebugDraw::vertex(const float* pos, unsigned int color)
{
	Vertex vert;
	vert.pos = vec3(pos[0], pos[1], pos[2]);
	vert.color = vec4(((color >> 24) & 0xff) / 255.0f, ((color >> 16) & 0xff) / 255.0f, ((color >> 8) & 0xff) / 255.0f, (color & 0xff) / 255.0f);
	points.Append(vert);
}

//------------------------------------------------------------------------------
/**
*/
void 
DebugDraw::vertex(const float x, const float y, const float z, unsigned int color)
{
    Vertex vert;
    vert.pos = vec3(x, y, z);
    vert.color = vec4(((color >> 24) & 0xff) / 255.0f, ((color >> 16) & 0xff) / 255.0f, ((color >> 8) & 0xff) / 255.0f, (color & 0xff) / 255.0f);
    points.Append(vert);
}

//------------------------------------------------------------------------------
/**
*/
void
DebugDraw::vertex(const float* pos, unsigned int color, const float* uv)
{
    this->vertex(pos, color);
}

//------------------------------------------------------------------------------
/**
*/
void 
DebugDraw::vertex(const float x, const float y, const float z, unsigned int color, const float u, const float v)
{
    Vertex vert;
    vert.pos = vec3(x, y, z);
    vert.color = vec4(((color >> 24) & 0xff) / 255.0f, ((color >> 16) & 0xff) / 255.0f, ((color >> 8) & 0xff) / 255.0f, (color & 0xff) / 255.0f);
    points.Append(vert);
}

//------------------------------------------------------------------------------
/**
*/
void 
DebugDraw::end()
{
	if(points.Size() == 0)
	{
		return;
	}	
	switch(current)
	{
		case DU_DRAW_POINTS:
		{
			for (int i = 0, k = points.Size(); i < k; i++)
			{
                Debug::DrawPoint(points[i].pos, 15.0f, points[i].color, this->flag);
			}
		}
		break;
		case DU_DRAW_LINES:
		{
            for (int i = 0, k = points.Size(); i + 1 < k; i += 2)
			{
                Debug::DrawLine(points[i].pos, points[i + 1].pos, 5.0f, points[i].color, points[i + 1].color, this->flag);
            }
		}
		break;
		case DU_DRAW_TRIS:
        {
            for (int i = 0, k = points.Size(); i + 2 < k; i += 3)
            {
                Debug::DrawTriangleEdges(points[i].pos, points[i + 1].pos, points[i + 2].pos, 5.0f, points[i].color, this->flag);
            }
		}
		break;
		case DU_DRAW_QUADS:
		{
            for (int i = 0, k = points.Size(); i + 3 < k; i += 4)
			{
                Debug::DrawQuad(points[i].pos, points[i + 1].pos, points[i + 2].pos, points[i + 3].pos, points[i].color, this->flag | Debug::DrawFlag_Solid);
			}
		}
		break;			
	}

}


}
