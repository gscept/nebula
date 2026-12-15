#pragma once
//------------------------------------------------------------------------------
/**
    @namespace Debug

    @see Debug::DrawBackend
    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "core/types.h"
#include "math/bbox.h"
#include "math/mat4.h"
#include "math/vec3.h"
#include "math/vec4.h"

namespace Debug
{

enum DrawFlag
{
    DrawFlag_CheckDepth = 0x1,    // hidden behind what the frame has already drawn
    DrawFlag_AlwaysOnTop = 0x2,   // drawn over what the frame has drawn
    DrawFlag_Wireframe = 0x4,     // a shape as its edges
    DrawFlag_Solid = 0x8,         // a shape filled in
    DrawFlag_Translucent = 0x10,  // the color's alpha blends with what is behind it, and no depth is written
};

struct DrawBackend
{
    /// size is the point's diameter in pixels
    void (*Point)(const Math::vec3& position, const Math::vec4& color, float size, uint32_t flags) = nullptr;
    /// width is the line's width in pixels. color0 is at from, color1 at to
    void (*Line)(const Math::vec3& from, const Math::vec3& to, const Math::vec4& color0, const Math::vec4& color1, float width, uint32_t flags) = nullptr;
    /// the colors are at a, b and c. DrawFlag_Wireframe asks for the three edges, otherwise the face
    void (*Triangle)(const Math::vec3& a, const Math::vec3& b, const Math::vec3& c, const Math::vec4& colorA, const Math::vec4& colorB, const Math::vec4& colorC, uint32_t flags) = nullptr;
    /// a label at a point in the world. size is the text height in pixels
    void (*Text)(const Math::vec3& position, const char* text, float size, const Math::vec4& color, uint32_t flags) = nullptr;
};

/// Set the draw backend for subsequent debug draw calls.
void SetDrawBackend(const DrawBackend& backend);
/// Clear the backend
void ClearDrawBackend();
/// Returns true if the backend is set
bool HasDrawBackend();

/// Draw a point. size is the diameter in pixels.
void DrawPoint(const Math::vec3& position, float size, const Math::vec4& color, uint32_t flags = DrawFlag_CheckDepth);
/// Draw a line between two points in the world. width is in pixels.
void DrawLine(const Math::vec3& from, const Math::vec3& to, float width, const Math::vec4& color, uint32_t flags = DrawFlag_CheckDepth);
/// Draw a line that changes color from one end to the other.
void DrawLine(const Math::vec3& from, const Math::vec3& to, float width, const Math::vec4& colorFrom, const Math::vec4& colorTo, uint32_t flags);
/// Draw the edges of a triangle. width is in pixels.
void DrawTriangleEdges(const Math::vec3& a, const Math::vec3& b, const Math::vec3& c, float width, const Math::vec4& color, uint32_t flags = DrawFlag_CheckDepth);
/// Draw a triangle. DrawFlag_Wireframe draws its edges instead of the face.
void DrawTriangle(const Math::vec3& a, const Math::vec3& b, const Math::vec3& c, const Math::vec4& color, uint32_t flags = DrawFlag_CheckDepth | DrawFlag_Solid);
/// Draw a triangle whose corners have one color each.
void DrawTriangle(const Math::vec3& a, const Math::vec3& b, const Math::vec3& c, const Math::vec4& colorA, const Math::vec4& colorB, const Math::vec4& colorC, uint32_t flags = DrawFlag_CheckDepth | DrawFlag_Solid);
/// Draw a four corner shape. DrawFlag_Wireframe draws its edges, otherwise it is filled in. width is
/// the edge width in pixels.
void DrawQuad(const Math::vec3& a, const Math::vec3& b, const Math::vec3& c, const Math::vec3& d, const Math::vec4& color, uint32_t flags = DrawFlag_CheckDepth, float width = 1.0f);
/// Draw a closed polyline: the points in order, and the last back to the first.
void DrawLineLoop(const Math::vec3* points, SizeT numPoints, float width, const Math::vec4& color, uint32_t flags = DrawFlag_CheckDepth);
/// Draw a box at its own position and size. width is the edge width in pixels.
void DrawBox(const Math::bbox& box, const Math::vec4& color, uint32_t flags = DrawFlag_CheckDepth | DrawFlag_Wireframe, float width = 1.0f);
/// Draw the unit cube at a transform: the transform's scale is the box's size.
void DrawBox(const Math::mat4& transform, const Math::vec4& color, uint32_t flags = DrawFlag_CheckDepth | DrawFlag_Wireframe, float width = 1.0f);
/// Draw a box at a transform, in the space the transform puts. A box that is turned is not axis aligned.
void DrawOrientedBox(const Math::mat4& transform, const Math::bbox& box, const Math::vec4& color, uint32_t flags = DrawFlag_CheckDepth | DrawFlag_Wireframe, float width = 1.0f);
/// Draw a ring in a plane. The normal is the plane the ring lies in, and numSegments how many lines it is cut into.
void DrawCircle(const Math::vec3& center, float radius, const Math::vec3& normal, const Math::vec4& color, float width, uint32_t flags = DrawFlag_CheckDepth, int numSegments = 24);
/// Draw a sphere around a point. width is the line width of the rings the sphere is drawn as.
void DrawSphere(const Math::vec3& center, float radius, const Math::vec4& color, uint32_t flags = DrawFlag_CheckDepth | DrawFlag_Wireframe, float width = 1.0f);
/// Draw the unit sphere at a transform: the transform's scale is the sphere's size.
void DrawSphere(const Math::mat4& transform, const Math::vec4& color, uint32_t flags = DrawFlag_CheckDepth | DrawFlag_Wireframe, float width = 1.0f);
/// Draw a tube from one point to the other. width is the line width in pixels.
void DrawCylinder(const Math::vec3& from, const Math::vec3& to, float radius, const Math::vec4& color, uint32_t flags = DrawFlag_CheckDepth, int numSegments = 16, float width = 1.0f);
/// Draw a tube that is wider at one end than at the other.
void DrawCone(const Math::vec3& from, const Math::vec3& to, float radiusFrom, float radiusTo, const Math::vec4& color, uint32_t flags = DrawFlag_CheckDepth, int numSegments = 16, float width = 1.0f);
/// Draw the three axes of a transform, in the colors the axes always have.
void DrawAxes(const Math::mat4& transform, float length, uint32_t flags = DrawFlag_CheckDepth, float width = 2.0f);
/// Draw a label at a point in the world. size is the text height in pixels.
void DrawText(const Math::vec3& position, const char* text, float size, const Math::vec4& color, uint32_t flags = DrawFlag_CheckDepth);

} // namespace Debug
