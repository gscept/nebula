#pragma once
//------------------------------------------------------------------------------
/**
    @class Math::BezierCurve

    A Bezier curve whose point type and number of control points are known at compile time.

    The curve goes from its first control point to its last, and the points in between pull the
    curve towards them. The point type says what one point of the curve holds: a plain number is a
    curve over time that gives a value, a vec2 is a line drawn on a plane, and a vec3 or a vec4 is
    a path through space. All that is stored is the control points themselves, so a curve is a
    block of numbers that can be copied, put in a component, or sent to a script.

    The number of points is at least three, because a curve with fewer has nothing to bend with.
    Three and four points are the shapes most often used, and those two are evaluated with a form
    written out for them instead of the general one.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "core/types.h"
#include "math/scalar.h"
#include "math/vec2.h"
#include "math/vec3.h"
#include "math/vec4.h"

namespace Math
{

//------------------------------------------------------------------------------
/**
    How many numbers one control point of a curve holds: one for a plain number, and the components
    for a vector type. A type that is not listed here holds none, and a curve made of it is refused.
*/
template<class VALUE>
struct BezierNumComponents
{
    static constexpr int value = 0;
};

template<> struct BezierNumComponents<scalar> { static constexpr int value = 1; };
template<> struct BezierNumComponents<vec2> { static constexpr int value = 2; };
template<> struct BezierNumComponents<vec3> { static constexpr int value = 3; };
template<> struct BezierNumComponents<vec4> { static constexpr int value = 4; };

//------------------------------------------------------------------------------
/**
    @class Math::BezierCurve

    A curve of NUM_CONTROL_POINTS control points of type VALUE. The points are stored one after the other,
    so the curve is a fixed block of VALUE.
*/
template<class VALUE, int NUM_CONTROL_POINTS = 3>
class BezierCurve
{
    static_assert(NUM_CONTROL_POINTS >= 3, "a bezier curve is bent by the points between its ends, so it needs at least three");
    static_assert(BezierNumComponents<VALUE>::value > 0, "a bezier curve is made of numbers, a plain number, or a vec2, vec3 or vec4");

public:
    /// the control points the curve is drawn with
    static constexpr int NumPoints = NUM_CONTROL_POINTS;
    /// how many numbers one control point holds
    static constexpr int NumComponents = BezierNumComponents<VALUE>::value;

    /// constructor, every control point at zero
    BezierCurve() : points{} {}
    /// constructor, from the control points in order, start first. Only for a curve of three points
    BezierCurve(const VALUE& p0, const VALUE& p1, const VALUE& p2)
        requires (NUM_CONTROL_POINTS == 3)
        : points{p0, p1, p2} {}
    /// constructor, from the control points in order, start first. Only for a curve of four points
    BezierCurve(const VALUE& p0, const VALUE& p1, const VALUE& p2, const VALUE& p3)
        requires (NUM_CONTROL_POINTS == 4)
        : points{p0, p1, p2, p3} {}

    /// returns the number of control points the curve is drawn with
    SizeT GetNumPoints() const;
    /// the control point at index, the first is where the curve starts
    const VALUE& GetPoint(IndexT index) const;
    /// change one control point
    void SetPoint(IndexT index, const VALUE& point);
    /// set all control points at once, from the start of the curve to its end
    void SetPoints(VALUE* points, SizeT count);
    /// the control points as they are stored, first is where the curve starts
    const VALUE* GetPoints() const;

    /// the point of the curve at t, which goes from 0 at the first control point to 1 at the last
    VALUE Eval(float t) const;
    /// how fast, and in which direction, the curve moves through the point at t
    VALUE EvalTangent(float t) const;

private:
    /// the curve folded up for one evaluation: each point is read once
    VALUE EvalQuadratic(float t) const;
    /// the same for a cubic, written out so no temporary points are made
    VALUE EvalCubic(float t) const;
    /// the general form, which works for any number of points
    VALUE EvalGeneral(float t) const;

    VALUE points[NUM_CONTROL_POINTS];
};

//------------------------------------------------------------------------------
template<class VALUE, int NUM_CONTROL_POINTS>
inline SizeT
BezierCurve<VALUE, NUM_CONTROL_POINTS>::GetNumPoints() const
{
    return NUM_CONTROL_POINTS;
}

//------------------------------------------------------------------------------
template<class VALUE, int NUM_CONTROL_POINTS>
inline const VALUE&
BezierCurve<VALUE, NUM_CONTROL_POINTS>::GetPoint(IndexT index) const
{
    n_assert(index >= 0 && index < NUM_CONTROL_POINTS);
    return this->points[index];
}

//------------------------------------------------------------------------------
template<class VALUE, int NUM_CONTROL_POINTS>
inline void
BezierCurve<VALUE, NUM_CONTROL_POINTS>::SetPoint(IndexT index, const VALUE& point)
{
    n_assert(index >= 0 && index < NUM_CONTROL_POINTS);
    this->points[index] = point;
}

//------------------------------------------------------------------------------
/**
    Points the list does not reach keep the curve where they are.
*/
template<class VALUE, int NUM_CONTROL_POINTS>
inline void
BezierCurve<VALUE, NUM_CONTROL_POINTS>::SetPoints(VALUE* points, SizeT count)
{
    const SizeT num = count < NUM_CONTROL_POINTS ? count : NUM_CONTROL_POINTS;
    for (SizeT i = 0; i < num; i++)
    {
        this->points[i] = points[i];
    }
}

//------------------------------------------------------------------------------
template<class VALUE, int NUM_CONTROL_POINTS>
inline const VALUE*
BezierCurve<VALUE, NUM_CONTROL_POINTS>::GetPoints() const
{
    return this->points;
}

//------------------------------------------------------------------------------
/**
    The curve at t. Three and four points have their own form, the rest are walked with the general
    one, which cuts the list of points in half again and again until one point is left.
*/
template<class VALUE, int NUM_CONTROL_POINTS>
inline VALUE
BezierCurve<VALUE, NUM_CONTROL_POINTS>::Eval(float t) const
{
    if constexpr (NUM_CONTROL_POINTS == 3)
    {
        return this->EvalQuadratic(t);
    }
    else if constexpr (NUM_CONTROL_POINTS == 4)
    {
        return this->EvalCubic(t);
    }
    else
    {
        return this->EvalGeneral(t);
    }
}

//------------------------------------------------------------------------------
/**
    Two points half way between the control points, and one half way between those: four adds and
    two multiplies, which is as short as a quadratic gets.
*/
template<class VALUE, int NUM_CONTROL_POINTS>
inline VALUE
BezierCurve<VALUE, NUM_CONTROL_POINTS>::EvalQuadratic(float t) const
{
    const VALUE first = this->points[0] + (this->points[1] - this->points[0]) * t;
    const VALUE second = this->points[1] + (this->points[2] - this->points[1]) * t;
    return first + (second - first) * t;
}

//------------------------------------------------------------------------------
/**
    The cubic polynomial folded up, made from the steps between the control points so no temporary
    point is needed: c0 + t*(c1 + t*(c2 + t*c3)).
*/
template<class VALUE, int NUM_CONTROL_POINTS>
inline VALUE
BezierCurve<VALUE, NUM_CONTROL_POINTS>::EvalCubic(float t) const
{
    const VALUE step1 = this->points[1] - this->points[0];
    const VALUE step2 = this->points[2] - this->points[1];
    const VALUE step3 = this->points[3] - this->points[2];

    const VALUE c1 = step1 * 3.0f;
    const VALUE c2 = (step2 - step1) * 3.0f;
    const VALUE c3 = (step3 - step2) - (step2 - step1);

    return this->points[0] + (c1 + (c2 + c3 * t) * t) * t;
}

//------------------------------------------------------------------------------
/**
    The general form: t cuts every neighbouring pair of points down to one point, and the curve walks
    that until one is left.
*/
template<class VALUE, int NUM_CONTROL_POINTS>
inline VALUE
BezierCurve<VALUE, NUM_CONTROL_POINTS>::EvalGeneral(float t) const
{
    VALUE work[NUM_CONTROL_POINTS];
    for (int i = 0; i < NUM_CONTROL_POINTS; i++)
    {
        work[i] = this->points[i];
    }
    for (int level = NUM_CONTROL_POINTS - 1; level > 0; level--)
    {
        for (int i = 0; i < level; i++)
        {
            work[i] = work[i] + (work[i + 1] - work[i]) * t;
        }
    }
    return work[0];
}

//------------------------------------------------------------------------------
/**
    How the curve moves through the point at t. The curve's speed is itself a curve of one point
    fewer, made from the steps between the control points, so this evaluates that one.
*/
template<class VALUE, int NUM_CONTROL_POINTS>
inline VALUE
BezierCurve<VALUE, NUM_CONTROL_POINTS>::EvalTangent(float t) const
{
    constexpr int numSteps = NUM_CONTROL_POINTS - 1;
    VALUE steps[numSteps];
    for (int i = 0; i < numSteps; i++)
    {
        steps[i] = (this->points[i + 1] - this->points[i]) * float(NUM_CONTROL_POINTS - 1);
    }
    for (int level = numSteps - 1; level > 0; level--)
    {
        for (int i = 0; i < level; i++)
        {
            steps[i] = steps[i] + (steps[i + 1] - steps[i]) * t;
        }
    }
    return steps[0];
}

} // namespace Math
