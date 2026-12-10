//------------------------------------------------------------------------------
//  curvetest.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "stdneb.h"
#include "curvetest.h"
#include "curves/curve.h"
#include "curves/curveresource.h"
#include "curves/curveloader.h"
#include "io/uri.h"
#include "io/ioserver.h"
#include "testbase/stackdebug.h"

using namespace Curves;

static const float TEST_EPSILON = 0.0001f;

namespace Test
{

__ImplementClass(Test::CurveTest, 'CVTT', Test::TestCase)

//------------------------------------------------------------------------------
/**
    A curve that runs straight between two points: one at the start of the domain, one at its end.
*/
static Curve
MakeRamp(float startValue, float endValue)
{
    Curve curve;
    curve.AddPoint(0.0f, startValue);
    curve.AddPoint(1.0f, endValue);
    curve.SetPoint(0, 0.0f, startValue, 0.0f, 0.0f, Curves::CurveInterpolation_Linear);
    curve.SetPoint(1, 1.0f, endValue, 0.0f, 0.0f, Curves::CurveInterpolation_Linear);
    return curve;
}

//------------------------------------------------------------------------------
/**
*/
void
CurveTest::Run()
{
    // a curve without points is zero everywhere, which is what a curve that was only made is
    Curve empty;
    VERIFY(0.0f == empty.GetNumPoints());
    VERIFY(0.0f == empty.GetNumBakedPoints());
    VERIFY(Math::nearequal(0.0f, empty.SampleExact(0.0f), TEST_EPSILON));
    VERIFY(Math::nearequal(0.0f, empty.Sample(0.42f), TEST_EPSILON));
    VERIFY(Math::nearequal(0.0f, empty.SampleNormalized(0.9f), TEST_EPSILON));

    // a curve starts over 0..1 in both directions, and is baked into a number of samples
    Curve ramp = MakeRamp(0.0f, 1.0f);
    VERIFY(Math::nearequal(0.0f, ramp.GetDomainMin(), TEST_EPSILON));
    VERIFY(Math::nearequal(1.0f, ramp.GetDomainMax(), TEST_EPSILON));
    VERIFY(Math::nearequal(0.0f, ramp.GetValueMin(), TEST_EPSILON));
    VERIFY(Math::nearequal(1.0f, ramp.GetValueMax(), TEST_EPSILON));
    VERIFY(64 == ramp.GetBakeResolution());
    VERIFY(64 == ramp.GetNumBakedPoints());
    VERIFY(2 == ramp.GetNumPoints());

    // a straight run: the value is where the place along the domain says it should be, and a place
    // outside the domain keeps the value of the end it went past
    VERIFY(Math::nearequal(0.0f, ramp.SampleExact(0.0f), TEST_EPSILON));
    VERIFY(Math::nearequal(1.0f, ramp.SampleExact(1.0f), TEST_EPSILON));
    VERIFY(Math::nearequal(0.25f, ramp.SampleExact(0.25f), TEST_EPSILON));
    VERIFY(Math::nearequal(0.0f, ramp.SampleExact(-0.5f), TEST_EPSILON));
    VERIFY(Math::nearequal(1.0f, ramp.SampleExact(3.0f), TEST_EPSILON));

    // what the samples say is what the points say. Between two points that run straight the samples
    // are on the line, so reading the table and working the value out say the same thing
    VERIFY(Math::nearequal(0.25f, ramp.Sample(0.25f), TEST_EPSILON));
    VERIFY(Math::nearequal(0.7125f, ramp.Sample(0.7125f), TEST_EPSILON));
    for (IndexT i = 0; i < (IndexT)ramp.GetNumBakedPoints(); i++)
    {
        const float domain = ramp.GetBakedDomain(i);
        VERIFY(Math::nearequal(ramp.GetBakedValue(i), ramp.SampleExact(domain), TEST_EPSILON));
    }
    VERIFY(Math::nearequal(0.0f, ramp.GetBakedValue(0), TEST_EPSILON));
    VERIFY(Math::nearequal(1.0f, ramp.GetBakedValue((IndexT)ramp.GetNumBakedPoints() - 1), TEST_EPSILON));
    VERIFY(Math::nearequal(0.0f, ramp.GetMinValue(), TEST_EPSILON));
    VERIFY(Math::nearequal(1.0f, ramp.GetMaxValue(), TEST_EPSILON));

    // a point that holds its value keeps it until the next point, and the next point's value is
    // what the end of the domain reads
    Curve step;
    step.AddPoint(0.0f, 5.0f);
    step.AddPoint(1.0f, 1.0f);
    step.SetPoint(0, 0.0f, 5.0f, 0.0f, 0.0f, Curves::CurveInterpolation_Constant);
    VERIFY(Math::nearequal(5.0f, step.SampleExact(0.0f), TEST_EPSILON));
    VERIFY(Math::nearequal(5.0f, step.SampleExact(0.999f), TEST_EPSILON));
    VERIFY(Math::nearequal(1.0f, step.SampleExact(1.0f), TEST_EPSILON));

    // a point that bends: the tangents are slopes in value per unit of domain, so a point leaving
    // at a slope of two reaches higher than the straight line between the points
    Curve bend;
    bend.AddPoint(0.0f, 0.0f);
    bend.AddPoint(1.0f, 1.0f);
    bend.SetPoint(0, 0.0f, 0.0f, 0.0f, 2.0f, Curves::CurveInterpolation_Cubic);
    bend.SetPoint(1, 1.0f, 1.0f, 0.0f, 0.0f, Curves::CurveInterpolation_Cubic);
    VERIFY(Math::nearequal(0.75f, bend.SampleExact(0.5f), TEST_EPSILON));
    VERIFY(Math::nearequal(0.0f, bend.SampleExact(0.0f), TEST_EPSILON));
    VERIFY(Math::nearequal(1.0f, bend.SampleExact(1.0f), TEST_EPSILON));

    // the slope is per unit of domain, so a domain twice as long covers it over twice the distance
    Curve wideBend;
    wideBend.SetDomain(0.0f, 2.0f);
    wideBend.AddPoint(0.0f, 0.0f);
    wideBend.AddPoint(2.0f, 1.0f);
    wideBend.SetPoint(0, 0.0f, 0.0f, 0.0f, 2.0f, Curves::CurveInterpolation_Cubic);
    wideBend.SetPoint(1, 2.0f, 1.0f, 0.0f, 0.0f, Curves::CurveInterpolation_Cubic);
    VERIFY(Math::nearequal(1.0f, wideBend.SampleExact(1.0f), TEST_EPSILON));

    // a place along the curve, rather than a place on the domain, is counted in fractions of the
    // domain, so it says the same thing on a domain that does not start at zero
    Curve distant;
    distant.SetDomain(2.0f, 6.0f);
    distant.AddPoint(2.0f, 3.0f);
    distant.AddPoint(6.0f, 7.0f);
    distant.SetPoint(0, 2.0f, 3.0f, 0.0f, 0.0f, Curves::CurveInterpolation_Linear);
    distant.SetPoint(1, 6.0f, 7.0f, 0.0f, 0.0f, Curves::CurveInterpolation_Linear);
    distant.SetValueRange(3.0f, 7.0f);
    VERIFY(Math::nearequal(5.0f, distant.SampleNormalized(0.5f), TEST_EPSILON));
    VERIFY(Math::nearequal(2.0f, distant.GetBakedDomain(0), TEST_EPSILON));
    VERIFY(Math::nearequal(6.0f, distant.GetBakedDomain((IndexT)distant.GetNumBakedPoints() - 1), TEST_EPSILON));
    // what the curve reaches is told back as a fraction of what it is drawn between
    VERIFY(Math::nearequal(0.5f, distant.NormalizeValue(5.0f), TEST_EPSILON));
    VERIFY(Math::nearequal(5.0f, distant.DenormalizeValue(0.5f), TEST_EPSILON));

    // a new point goes between the points it belongs between, and a point that would sit on another
    // one is left out
    Curve many;
    many.AddPoint(0.0f, 0.0f);
    many.AddPoint(1.0f, 1.0f);
    const IndexT added = many.AddPoint(0.5f, 0.25f);
    VERIFY(1 == added);
    VERIFY(3 == many.GetNumPoints());
    VERIFY(Math::nearequal(0.5f, many.GetPoint(1).domain(), TEST_EPSILON));
    VERIFY(InvalidIndex == many.AddPoint(0.5f, 0.9f));
    VERIFY(3 == many.GetNumPoints());
    many.RemovePoint(1);
    VERIFY(2 == many.GetNumPoints());

    // tangents that follow the curve make it pass through every point it is given
    Curve smooth;
    smooth.AddPoint(0.0f, 0.0f);
    smooth.AddPoint(0.25f, 0.8f);
    smooth.AddPoint(0.75f, 0.1f);
    smooth.AddPoint(1.0f, 0.6f);
    smooth.AutoTangents();
    for (IndexT i = 0; i < (IndexT)smooth.GetNumPoints(); i++)
    {
        VERIFY(Math::nearequal(smooth.GetPoint(i).value(), smooth.SampleExact(smooth.GetPoint(i).domain()), TEST_EPSILON));
    }
    // the curve is baked again after every change, so the table never lags behind the points
    for (IndexT i = 0; i < (IndexT)smooth.GetNumBakedPoints(); i++)
    {
        VERIFY(Math::nearequal(smooth.GetBakedValue(i), smooth.SampleExact(smooth.GetBakedDomain(i)), TEST_EPSILON));
    }
    smooth.FlattenTangents();
    VERIFY(Math::nearequal(0.0f, smooth.GetPoint(1).out_tangent(), TEST_EPSILON));

    // the bake resolution says how many samples there are, and the samples still cover the domain
    smooth.SetBakeResolution(9);
    VERIFY(9 == smooth.GetNumBakedPoints());
    VERIFY(Math::nearequal(smooth.GetDomainMin(), smooth.GetBakedDomain(0), TEST_EPSILON));
    VERIFY(Math::nearequal(smooth.GetDomainMax(), smooth.GetBakedDomain(8), TEST_EPSILON));

    // --- the file format

    Curve authored;
    authored.SetName("fall_speed");
    authored.SetDomain(0.0f, 4.0f);
    authored.SetValueRange(-2.0f, 8.0f);
    authored.SetBakeResolution(16);
    authored.AddPoint(0.0f, 1.0f);
    authored.AddPoint(2.0f, 6.0f);
    authored.AddPoint(4.0f, 3.0f);
    authored.SetPoint(0, 0.0f, 1.0f, 0.0f, 1.5f, Curves::CurveInterpolation_Cubic);
    authored.SetPoint(1, 2.0f, 6.0f, -0.5f, 0.25f, Curves::CurveInterpolation_Cubic);
    authored.SetPoint(2, 4.0f, 3.0f, 0.0f, 0.0f, Curves::CurveInterpolation_Linear);

    const Util::Blob saved = CurveSerialize(authored);
    VERIFY(saved.IsValid());

    Curve loaded;
    Util::String error;
    VERIFY(CurveSetup(loaded, saved.GetPtr(), (SizeT)saved.Size(), error));
    VERIFY(loaded.GetName() == "fall_speed");
    VERIFY(Math::nearequal(0.0f, loaded.GetDomainMin(), TEST_EPSILON));
    VERIFY(Math::nearequal(4.0f, loaded.GetDomainMax(), TEST_EPSILON));
    VERIFY(Math::nearequal(-2.0f, loaded.GetValueMin(), TEST_EPSILON));
    VERIFY(Math::nearequal(8.0f, loaded.GetValueMax(), TEST_EPSILON));
    VERIFY(16 == loaded.GetBakeResolution());
    VERIFY(3 == loaded.GetNumPoints());
    for (IndexT i = 0; i < 3; i++)
    {
        VERIFY(Math::nearequal(authored.GetPoint(i).domain(), loaded.GetPoint(i).domain(), TEST_EPSILON));
        VERIFY(Math::nearequal(authored.GetPoint(i).value(), loaded.GetPoint(i).value(), TEST_EPSILON));
        VERIFY(Math::nearequal(authored.GetPoint(i).in_tangent(), loaded.GetPoint(i).in_tangent(), TEST_EPSILON));
        VERIFY(Math::nearequal(authored.GetPoint(i).out_tangent(), loaded.GetPoint(i).out_tangent(), TEST_EPSILON));
        VERIFY(authored.GetPoint(i).interp() == loaded.GetPoint(i).interp());
    }
    // the curve that came back from the file reads the same as the one that went in
    for (int step = 0; step <= 8; step++)
    {
        const float domain = 0.5f * float(step);
        VERIFY(Math::nearequal(authored.SampleExact(domain), loaded.SampleExact(domain), TEST_EPSILON));
        VERIFY(Math::nearequal(authored.Sample(domain), loaded.Sample(domain), TEST_EPSILON));
    }

    // bytes that are not a curve are turned away, and told to be not a curve
    Curve refused;
    const Util::String notACurve = "this is a curve, but not in the format";
    VERIFY(!CurveSetup(refused, notACurve.AsCharPtr(), notACurve.Length(), error));
    VERIFY(error == "not a curve");
    VERIFY(!CurveSetup(refused, notACurve.AsCharPtr(), 4, error));

    // a curve written to a file and read back is the curve that went in. The folder is not made by
    // hand here, because saving a curve makes the folders its file names
    const IO::URI file("temp:curves/nested/nebula_curve_test.ncurve");
    VERIFY(SaveCurveFile(file, authored, error));
    Curve fromFile;
    VERIFY(LoadCurveFile(file, fromFile, error));
    VERIFY(3 == fromFile.GetNumPoints());
    // the point that is on the curve is what the curve says at that place. The sample table is
    // coarser than that, so reading it lands near the point rather than on it
    VERIFY(Math::nearequal(6.0f, fromFile.SampleExact(2.0f), TEST_EPSILON));
    VERIFY(Math::abs(6.0f - fromFile.Sample(2.0f)) < 0.1f);
    VERIFY(!LoadCurveFile(IO::URI("temp:curves/nebula_curve_that_is_not_there.ncurve"), fromFile, error));

    // A loader that reads in the calling thread has no reading thread of its own. Throwing such a
    // loader away has to be safe, and doing it twice in a row has to be safe as well
    Ptr<Curves::CurveLoader> loader = Curves::CurveLoader::Create();
    loader->Setup();
    VERIFY(loader.isvalid());
    loader->Discard();
    loader->Discard();
    VERIFY(loader.isvalid());
    loader = nullptr;
}

} // namespace Test
