//------------------------------------------------------------------------------
//  beziertest.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "stdneb.h"
#include "beziertest.h"
#include "math/bezier.h"
#include "io/jsonreader.h"
#include "io/jsonwriter.h"
#include "io/memorystream.h"
#include "testbase/stackdebug.h"

using namespace Math;

static const scalar TEST_EPSILON = 0.0001f;

//------------------------------------------------------------------------------
/**
    Two numbers that are as equal as a curve worked out in floats can be.
*/
static bool
nearly_equal(scalar a, scalar b, scalar epsilon)
{
    return Math::nearequal(a, b, epsilon);
}

//------------------------------------------------------------------------------
/**
    How many ways k of n things can be picked, which is what the reference form below weights the
    control points with.
*/
static scalar
Binom(int n, int k)
{
    scalar result = 1.0f;
    for (int i = 1; i <= k; i++)
    {
        result = result * scalar(n - i + 1) / scalar(i);
    }
    return result;
}

//------------------------------------------------------------------------------
/**
    The curve as it is written in books: each control point weighted by how far the point along the
    curve is. This is what the curve is checked against, because it is written the long way and
    shares nothing with the forms being tested.
*/
static scalar
BernsteinValue(const scalar* points, int numPoints, scalar t)
{
    const int n = numPoints - 1;
    scalar value = 0.0f;
    for (int i = 0; i <= n; i++)
    {
        value += Binom(n, i) * Math::pow(t, i) * Math::pow(1.0f - t, n - i) * points[i];
    }
    return value;
}

namespace Test
{

__ImplementClass(Test::BezierTest, 'BZCT', Test::TestCase)

//------------------------------------------------------------------------------
/**
*/
void
BezierTest::Run()
{
    // what the curve is made of is known while it compiles
    constexpr int sevenPoints = BezierCurve<scalar, 7>::NumPoints;
    VERIFY(3 == BezierCurve<scalar>::NumPoints);
    VERIFY(7 == sevenPoints);
    VERIFY(1 == BezierCurve<scalar>::NumComponents);
    VERIFY(2 == BezierCurve<vec2>::NumComponents);
    VERIFY(3 == BezierCurve<vec3>::NumComponents);
    VERIFY(4 == BezierCurve<vec4>::NumComponents);

    BezierCurve<scalar> quad(scalar(1), scalar(7), scalar(3));
    VERIFY(3 == quad.GetNumPoints());

    // the curve starts at its first point and ends at its last, however many points it has
    VERIFY(nearly_equal(scalar(1), quad.Eval(0.0f), TEST_EPSILON));
    VERIFY(nearly_equal(scalar(3), quad.Eval(1.0f), TEST_EPSILON));

    BezierCurve<scalar, 4> cubic(scalar(-2), scalar(5), scalar(0), scalar(4));
    VERIFY(nearly_equal(scalar(-2), cubic.Eval(0.0f), TEST_EPSILON));
    VERIFY(nearly_equal(scalar(4), cubic.Eval(1.0f), TEST_EPSILON));

    BezierCurve<scalar, 6> six;
    scalar sixPoints[6] = { scalar(2), scalar(-1), scalar(9), scalar(4), scalar(0), scalar(6) };
    six.SetPoints(sixPoints, 6);
    VERIFY(nearly_equal(scalar(2), six.Eval(0.0f), TEST_EPSILON));
    VERIFY(nearly_equal(scalar(6), six.Eval(1.0f), TEST_EPSILON));

    // the three ways of evaluating are checked against the long form, one control point count for
    // each: the short quadratic, the short cubic, and the general one
    for (int step = 0; step <= 10; step++)
    {
        const scalar t = scalar(step) / scalar(10);

        const scalar quadPoints[3] = { scalar(1), scalar(7), scalar(3) };
        VERIFY(nearly_equal(BernsteinValue(quadPoints, 3, t), quad.Eval(t), TEST_EPSILON));

        const scalar cubicPoints[4] = { scalar(-2), scalar(5), scalar(0), scalar(4) };
        VERIFY(nearly_equal(BernsteinValue(cubicPoints, 4, t), cubic.Eval(t), TEST_EPSILON));

        VERIFY(nearly_equal(BernsteinValue(sixPoints, 6, t), six.Eval(t), TEST_EPSILON));
    }

    // control points that lie in a straight line make the curve that straight line, and move along
    // it evenly, so the value is where the place along the curve says it should be
    BezierCurve<scalar, 4> line(scalar(0), scalar(1), scalar(2), scalar(3));
    VERIFY(nearly_equal(scalar(1.5), line.Eval(0.5f), TEST_EPSILON));
    VERIFY(nearly_equal(scalar(2.25), line.Eval(0.75f), TEST_EPSILON));

    // the speed along that line is the same everywhere: a cubic covers three steps over the curve
    VERIFY(nearly_equal(scalar(3), line.EvalTangent(0.0f), TEST_EPSILON));
    VERIFY(nearly_equal(scalar(3), line.EvalTangent(0.5f), TEST_EPSILON));
    VERIFY(nearly_equal(scalar(3), line.EvalTangent(1.0f), TEST_EPSILON));

    // a quadratic's speed is the straight line between its two steps
    BezierCurve<scalar> bend(scalar(0), scalar(4), scalar(0));
    VERIFY(nearly_equal(scalar(8), bend.EvalTangent(0.0f), TEST_EPSILON));
    VERIFY(nearly_equal(scalar(0), bend.EvalTangent(0.5f), TEST_EPSILON));
    VERIFY(nearly_equal(scalar(-8), bend.EvalTangent(1.0f), TEST_EPSILON));

    // a curve over three dimensions is the same curve in each of them, and its ends are its points
    BezierCurve<vec3> path(vec3(0, 0, 0), vec3(0, 3, 0), vec3(3, 3, 3));
    const vec3 start = path.Eval(0.0f);
    VERIFY(nearly_equal(scalar(0), start.x, TEST_EPSILON) &&
        nearly_equal(scalar(0), start.y, TEST_EPSILON) &&
        nearly_equal(scalar(0), start.z, TEST_EPSILON));
    const vec3 end = path.Eval(1.0f);
    VERIFY(nearly_equal(scalar(3), end.x, TEST_EPSILON) &&
        nearly_equal(scalar(3), end.y, TEST_EPSILON) &&
        nearly_equal(scalar(3), end.z, TEST_EPSILON));
    const vec3 middle = path.Eval(0.5f);
    // the middle of a curve through these points is the average of the first, the twice counted
    // middle point and the last
    VERIFY(nearly_equal(scalar(0.75), middle.x, TEST_EPSILON) &&
        nearly_equal(scalar(2.25), middle.y, TEST_EPSILON) &&
        nearly_equal(scalar(0.75), middle.z, TEST_EPSILON));

    // the points can be read back and changed one at a time
    path.SetPoint(1, vec3(6, 3, 0));
    VERIFY(nearly_equal(scalar(6), path.GetPoint(1).x, TEST_EPSILON));
    VERIFY(3 == path.GetNumPoints());

    // a curve that is made without points starts with them all at zero
    BezierCurve<vec2> empty;
    const vec2 zero = empty.Eval(0.37f);
    VERIFY(nearly_equal(scalar(0), zero.x, TEST_EPSILON) && nearly_equal(scalar(0), zero.y, TEST_EPSILON));

    // A curve written to json is the list of its control points, so what comes back from a file is
    // the same curve that went in.
    BezierCurve<scalar> ramp(scalar(0), scalar(0.75f), scalar(1));
    BezierCurve<vec3, 4> curvePath(vec3(0, 0, 0), vec3(1, 2, 0), vec3(2, 2, 1), vec3(3, 0, 4));

    Ptr<IO::MemoryStream> stream = IO::MemoryStream::Create();
    Ptr<IO::JsonWriter> writer = IO::JsonWriter::Create();
    writer->SetStream(stream);
    if (writer->Open())
    {
        writer->Add(ramp, "ramp");
        writer->Add(curvePath, "path");
        writer->Close();
    }
    stream->SetAccessMode(IO::Stream::AccessMode::ReadAccess);

    Ptr<IO::JsonReader> reader = IO::JsonReader::Create();
    reader->SetStream(stream);
    if (reader->Open())
    {
        BezierCurve<scalar> readRamp;
        reader->Get(readRamp, "ramp");
        VERIFY(nearly_equal(scalar(0.75f), readRamp.GetPoint(1), TEST_EPSILON));
        VERIFY(nearly_equal(scalar(1), readRamp.GetPoint(2), TEST_EPSILON));

        BezierCurve<vec3, 4> readPath;
        reader->Get(readPath, "path");
        VERIFY(4 == readPath.GetNumPoints());
        VERIFY(nearly_equal(scalar(2), readPath.GetPoint(2).x, TEST_EPSILON) &&
            nearly_equal(scalar(4), readPath.GetPoint(3).z, TEST_EPSILON));

        // A file that leaves points out leaves the curve at zero there rather than putting numbers
        // in the wrong places.
        BezierCurve<vec3, 7> wider;
        reader->Get(wider, "path");
        VERIFY(7 == wider.GetNumPoints());
        VERIFY(nearly_equal(scalar(3), wider.GetPoint(3).x, TEST_EPSILON) &&
            nearly_equal(scalar(0), wider.GetPoint(6).z, TEST_EPSILON));

        reader->Close();
    }
}

} // namespace Test
