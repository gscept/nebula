//------------------------------------------------------------------------------
//  debugdraw.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "debug/debugdraw.h"
#include "math/scalar.h"
#include "math/vec3.h"
#include "math/vec4.h"

namespace Debug
{

namespace
{
const float TwoPi = 6.2831853f;
const float HalfPi = 1.5707963f;

// what the renderer can draw. A run that never draws, which is what a dedicated server is, keeps an
// empty backend and every shape here returns at once
DrawBackend backend;

//------------------------------------------------------------------------------
/**
    A corner of a box: bit 0 is x, bit 1 is y and bit 2 is z, and a set bit is the high end of that
    axis.
*/
Math::vec3
BoxCorner(const Math::bbox& box, int index)
{
    return Math::vec3(
        (index & 1) != 0 ? box.pmax.x : box.pmin.x,
        (index & 2) != 0 ? box.pmax.y : box.pmin.y,
        (index & 4) != 0 ? box.pmax.z : box.pmin.z);
}

//------------------------------------------------------------------------------
/**
    The eight corners of a box, put where the transform puts.
*/
void
BoxCorners(const Math::bbox& box, const Math::mat4& transform, Math::vec3* outCorners)
{
    for (int i = 0; i < 8; i++)
    {
        const Math::vec3 corner = BoxCorner(box, i);
        outCorners[i] = Math::xyz(transform * Math::vec4(corner.x, corner.y, corner.z, 1.0f));
    }
}

//------------------------------------------------------------------------------
/**
    The twelve edges of a box. An edge joins the corner whose bit is not set to the corner that has
    the bit set.
*/
void
BoxEdges(const Math::vec3* corners, float width, const Math::vec4& color, uint32_t flags)
{
    for (int i = 0; i < 8; i++)
    {
        for (int bit = 1; bit <= 4; bit <<= 1)
        {
            if ((i & bit) == 0)
            {
                DrawLine(corners[i], corners[i | bit], width, color, flags);
            }
        }
    }
}

//------------------------------------------------------------------------------
/**
    The six faces of a box, filled in.
*/
void
BoxFaces(const Math::vec3* corners, const Math::vec4& color, uint32_t flags, float width)
{
    // the faces as their four corners, walked round the face. The numbering is the corners' own
    static const int faces[6][4] = {
        { 0, 1, 3, 2 },
        { 4, 6, 7, 5 },
        { 0, 2, 6, 4 },
        { 1, 5, 7, 3 },
        { 0, 4, 5, 1 },
        { 2, 3, 7, 6 },
    };
    for (int f = 0; f < 6; f++)
    {
        const Math::vec3& a = corners[faces[f][0]];
        const Math::vec3& b = corners[faces[f][1]];
        const Math::vec3& c = corners[faces[f][2]];
        const Math::vec3& d = corners[faces[f][3]];
        DrawQuad(a, b, c, d, color, flags | DrawFlag_Solid, width);
    }
}

//------------------------------------------------------------------------------
/**
    Two axes that stand in the plane the normal points out of. Any axis that is not the normal will
    do to start from, and crossing it twice puts the ring's own axes.
*/
void
CircleBasis(const Math::vec3& normal, Math::vec3& outU, Math::vec3& outV)
{
    const Math::vec3 helper = Math::abs(normal.y) < 0.9f ? Math::vec3(0.0f, 1.0f, 0.0f) : Math::vec3(1.0f, 0.0f, 0.0f);
    outU = Math::normalize(Math::cross(normal, helper));
    outV = Math::normalize(Math::cross(normal, outU));
}

//------------------------------------------------------------------------------
/**
    A point on a ring: the center, plus the radius along the angle measured from the ring's u axis.
*/
Math::vec3
CirclePoint(const Math::vec3& center, const Math::vec3& u, const Math::vec3& v, float radius, float angle)
{
    return center + u * (radius * Math::cos(angle)) + v * (radius * Math::sin(angle));
}

//------------------------------------------------------------------------------
/**
    A point on a sphere: the angle around the y axis and the angle off the equator put it, and the
    transform puts the sphere wherever it is drawn.
*/
Math::vec3
SpherePoint(float angleAroundY, float angleOffEquator, const Math::mat4& transform)
{
    const Math::vec3 unit(
        Math::cos(angleOffEquator) * Math::cos(angleAroundY),
        Math::sin(angleOffEquator),
        Math::cos(angleOffEquator) * Math::sin(angleAroundY));
    return Math::xyz(transform * Math::vec4(unit.x, unit.y, unit.z, 1.0f));
}

//------------------------------------------------------------------------------
/**
    A filled sphere as a grid of faces from pole to pole.
*/
void
SphereFaces(const Math::mat4& transform, const Math::vec4& color, uint32_t flags, float width, int segments, int rings)
{
    for (int i = 0; i < rings; i++)
    {
        const float phi0 = -HalfPi + TwoPi * (float)i / (float)rings;
        const float phi1 = -HalfPi + TwoPi * (float)(i + 1) / (float)rings;
        for (int j = 0; j < segments; j++)
        {
            const float theta0 = TwoPi * (float)j / (float)segments;
            const float theta1 = TwoPi * (float)(j + 1) / (float)segments;

            const Math::vec3 near0 = SpherePoint(theta0, phi0, transform);
            const Math::vec3 near1 = SpherePoint(theta1, phi0, transform);
            const Math::vec3 far0 = SpherePoint(theta0, phi1, transform);
            const Math::vec3 far1 = SpherePoint(theta1, phi1, transform);

            // both ways round, so a face is seen whichever way the renderer culls
            DrawQuad(near0, near1, far1, far0, color, flags | DrawFlag_Solid, width);
            DrawQuad(near0, far0, far1, near1, color, flags | DrawFlag_Solid, width);
        }
    }
}

} // namespace

//------------------------------------------------------------------------------
/**
*/
void
SetDrawBackend(const DrawBackend& newBackend)
{
    backend = newBackend;
}

//------------------------------------------------------------------------------
/**
*/
void
ClearDrawBackend()
{
    backend = DrawBackend();
}

//------------------------------------------------------------------------------
/**
*/
bool
HasDrawBackend()
{
    return backend.Point != nullptr || backend.Line != nullptr || backend.Triangle != nullptr || backend.Text != nullptr;
}

//------------------------------------------------------------------------------
/**
*/
void
DrawPoint(const Math::vec3& position, float size, const Math::vec4& color, uint32_t flags)
{
    if (backend.Point != nullptr)
    {
        backend.Point(position, color, size, flags);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
DrawLine(const Math::vec3& from, const Math::vec3& to, float width, const Math::vec4& color, uint32_t flags)
{
    if (backend.Line != nullptr)
    {
        backend.Line(from, to, color, color, width, flags);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
DrawLine(const Math::vec3& from, const Math::vec3& to, float width, const Math::vec4& colorFrom, const Math::vec4& colorTo, uint32_t flags)
{
    if (backend.Line != nullptr)
    {
        backend.Line(from, to, colorFrom, colorTo, width, flags);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
DrawTriangleEdges(const Math::vec3& a, const Math::vec3& b, const Math::vec3& c, float width, const Math::vec4& color, uint32_t flags)
{
    if (backend.Line != nullptr)
    {
        backend.Line(a, b, color, color, width, flags);
        backend.Line(b, c, color, color, width, flags);
        backend.Line(c, a, color, color, width, flags);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
DrawTriangle(const Math::vec3& a, const Math::vec3& b, const Math::vec3& c, const Math::vec4& color, uint32_t flags)
{
    DrawTriangle(a, b, c, color, color, color, flags);
}

//------------------------------------------------------------------------------
/**
*/
void
DrawTriangle(const Math::vec3& a, const Math::vec3& b, const Math::vec3& c, const Math::vec4& colorA, const Math::vec4& colorB, const Math::vec4& colorC, uint32_t flags)
{
    if ((flags & DrawFlag_Wireframe) != 0)
    {
        DrawTriangleEdges(a, b, c, 1.0f, colorA, flags);
    }
    else if (backend.Triangle != nullptr)
    {
        backend.Triangle(a, b, c, colorA, colorB, colorC, flags);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
DrawQuad(const Math::vec3& a, const Math::vec3& b, const Math::vec3& c, const Math::vec3& d, const Math::vec4& color, uint32_t flags, float width)
{
    if ((flags & DrawFlag_Solid) == 0 || backend.Triangle == nullptr)
    {
        DrawLine(a, b, width, color, flags);
        DrawLine(b, c, width, color, flags);
        DrawLine(c, d, width, color, flags);
        DrawLine(d, a, width, color, flags);
    }
    else
    {
        DrawTriangle(a, b, c, color, flags);
        DrawTriangle(a, c, d, color, flags);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
DrawLineLoop(const Math::vec3* points, SizeT numPoints, float width, const Math::vec4& color, uint32_t flags)
{
    if (backend.Line == nullptr || numPoints < 2)
    {
        return;
    }

    for (SizeT i = 0; i < numPoints; i++)
    {
        DrawLine(points[i], points[(i + 1) % numPoints], width, color, flags);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
DrawBox(const Math::bbox& box, const Math::vec4& color, uint32_t flags, float width)
{
    // the box is already in the world, so the transform that puts it is the one that changes nothing
    DrawOrientedBox(Math::mat4::identity, box, color, flags, width);
}

//------------------------------------------------------------------------------
/**
*/
void
DrawBox(const Math::mat4& transform, const Math::vec4& color, uint32_t flags, float width)
{
    Math::bbox unit;
    unit.pmin.set(-0.5f, -0.5f, -0.5f);
    unit.pmax.set(0.5f, 0.5f, 0.5f);
    DrawOrientedBox(transform, unit, color, flags, width);
}

//------------------------------------------------------------------------------
/**
*/
void
DrawOrientedBox(const Math::mat4& transform, const Math::bbox& box, const Math::vec4& color, uint32_t flags, float width)
{
    Math::vec3 corners[8];
    BoxCorners(box, transform, corners);
    if ((flags & DrawFlag_Solid) != 0)
    {
        BoxFaces(corners, color, flags, width);
    }
    if ((flags & DrawFlag_Wireframe) != 0 || (flags & DrawFlag_Solid) == 0)
    {
        BoxEdges(corners, width, color, flags);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
DrawCircle(const Math::vec3& center, float radius, const Math::vec3& normal, const Math::vec4& color, float width, uint32_t flags, int numSegments)
{
    if (backend.Line == nullptr || numSegments < 3)
    {
        return;
    }

    Math::vec3 u;
    Math::vec3 v;
    CircleBasis(Math::normalize(normal), u, v);

    Math::vec3 previous = CirclePoint(center, u, v, radius, 0.0f);
    for (int i = 1; i <= numSegments; i++)
    {
        const Math::vec3 next = CirclePoint(center, u, v, radius, TwoPi * (float)i / (float)numSegments);
        DrawLine(previous, next, width, color, flags);
        previous = next;
    }
}

//------------------------------------------------------------------------------
/**
*/
void
DrawSphere(const Math::vec3& center, float radius, const Math::vec4& color, uint32_t flags, float width)
{
    // the sphere is the unit sphere at a transform that makes it the right size and puts it where it
    // is drawn, which is the same shape a hand placed sphere is given
    Math::mat4 transform = Math::mat4::identity;
    transform.scale(Math::vec3(radius, radius, radius));
    transform.translate(center);
    DrawSphere(transform, color, flags, width);
}

//------------------------------------------------------------------------------
/**
*/
void
DrawSphere(const Math::mat4& transform, const Math::vec4& color, uint32_t flags, float width)
{
    if ((flags & DrawFlag_Solid) != 0 && backend.Triangle != nullptr)
    {
        // the grid the faces are cut into. This is a debug shape, so it is coarse on purpose
        SphereFaces(transform, color, flags, width, 16, 8);
        return;
    }

    if (backend.Line == nullptr)
    {
        return;
    }

    // the three rings that stand in the main planes. In the space the transform puts, they are the
    // sphere's own rings, and the transform's scale is the sphere's size
    const int segments = 16;
    Math::vec3 ring[16];
    for (int plane = 0; plane < 3; plane++)
    {
        for (int i = 0; i < segments; i++)
        {
            const float angle = TwoPi * (float)i / (float)segments;
            const Math::vec3 unit =
                plane == 0 ? Math::vec3(Math::cos(angle), Math::sin(angle), 0.0f) :
                plane == 1 ? Math::vec3(Math::cos(angle), 0.0f, Math::sin(angle)) :
                             Math::vec3(0.0f, Math::cos(angle), Math::sin(angle));
            ring[i] = Math::xyz(transform * Math::vec4(unit.x, unit.y, unit.z, 1.0f));
        }
        DrawLineLoop(ring, segments, width, color, flags);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
DrawCylinder(const Math::vec3& from, const Math::vec3& to, float radius, const Math::vec4& color, uint32_t flags, int numSegments, float width)
{
    DrawCone(from, to, radius, radius, color, flags, numSegments, width);
}

//------------------------------------------------------------------------------
/**
*/
void
DrawCone(const Math::vec3& from, const Math::vec3& to, float radiusFrom, float radiusTo, const Math::vec4& color, uint32_t flags, int numSegments, float width)
{
    if (backend.Line == nullptr || numSegments < 3)
    {
        return;
    }

    const Math::vec3 axis = to - from;
    const float length = Math::length(axis);
    const Math::vec3 normal = length > 0.0f ? axis * (1.0f / length) : Math::vec3(0.0f, 1.0f, 0.0f);

    Math::vec3 u;
    Math::vec3 v;
    CircleBasis(normal, u, v);

    // the rings keep a coarse count: this is a debug shape, and a tube does not need more than that
    const int segments = numSegments > 16 ? 16 : numSegments;
    Math::vec3 ringStart[16];
    Math::vec3 ringEnd[16];
    for (int i = 0; i < segments; i++)
    {
        const float angle = TwoPi * (float)i / (float)segments;
        ringStart[i] = CirclePoint(from, u, v, radiusFrom, angle);
        ringEnd[i] = CirclePoint(to, u, v, radiusTo, angle);
    }

    DrawLineLoop(ringStart, segments, width, color, flags);
    DrawLineLoop(ringEnd, segments, width, color, flags);

    // the sides: four lines round the tube is enough to see which way it goes
    const int sides = 4;
    for (int i = 0; i < sides; i++)
    {
        const IndexT at = (IndexT)((segments * i) / sides);
        DrawLine(ringStart[at], ringEnd[at], width, color, flags);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
DrawAxes(const Math::mat4& transform, float length, uint32_t flags, float width)
{
    if (backend.Line == nullptr)
    {
        return;
    }

    const Math::vec3 origin = Math::xyz(transform.position());
    DrawLine(origin, origin + Math::xyz(transform.row0()) * length, width, Math::vec4(1.0f, 0.0f, 0.0f, 1.0f), flags);
    DrawLine(origin, origin + Math::xyz(transform.row1()) * length, width, Math::vec4(0.0f, 1.0f, 0.0f, 1.0f), flags);
    DrawLine(origin, origin + Math::xyz(transform.row2()) * length, width, Math::vec4(0.0f, 0.0f, 1.0f, 1.0f), flags);
}

//------------------------------------------------------------------------------
/**
*/
void
DrawText(const Math::vec3& position, const char* text, float size, const Math::vec4& color, uint32_t flags)
{
    if (backend.Text != nullptr && text != nullptr)
    {
        backend.Text(position, text, size, color, flags);
    }
}

} // namespace Debug
