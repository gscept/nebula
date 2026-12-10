//------------------------------------------------------------------------------
//  @file curve.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "curve.h"

namespace Curves
{

/// how many samples a curve is baked into when nothing says otherwise, the same number the file starts with
static const uint DefaultBakeResolution = 64;
/// two points closer than this are taken as one, and there is nothing between them to sample
static const float MinPointSpan = 0.0001f;

//------------------------------------------------------------------------------
/**
*/
Curve::Curve()
    : domainMin(0.0f)
    , domainMax(1.0f)
    , valueMin(0.0f)
    , valueMax(1.0f)
    , bakeResolution(DefaultBakeResolution)
{
    // empty
}

//------------------------------------------------------------------------------
/**
*/
float
Curve::GetDomainMin() const
{
    return this->domainMin;
}

//------------------------------------------------------------------------------
/**
*/
float
Curve::GetDomainMax() const
{
    return this->domainMax;
}

//------------------------------------------------------------------------------
/**
*/
float
Curve::GetValueMin() const
{
    return this->valueMin;
}

//------------------------------------------------------------------------------
/**
*/
float
Curve::GetValueMax() const
{
    return this->valueMax;
}

//------------------------------------------------------------------------------
/**
    A domain that does not span anything is given a span of one, because every sample would
    otherwise be taken from the same place.
*/
void
Curve::SetDomain(float min, float max)
{
    this->domainMin = min;
    this->domainMax = max > min ? max : min + 1.0f;
    this->Bake();
}

//------------------------------------------------------------------------------
/**
*/
void
Curve::SetValueRange(float min, float max)
{
    this->valueMin = min;
    this->valueMax = max > min ? max : min + 1.0f;
}

//------------------------------------------------------------------------------
/**
*/
const Util::String&
Curve::GetName() const
{
    return this->name;
}

//------------------------------------------------------------------------------
/**
*/
void
Curve::SetName(const Util::String& name)
{
    this->name = name;
}

//------------------------------------------------------------------------------
/**
*/
SizeT
Curve::GetNumPoints() const
{
    return this->points.Size();
}

//------------------------------------------------------------------------------
/**
*/
const CurvePoint&
Curve::GetPoint(IndexT index) const
{
    n_assert(index >= 0 && index < (IndexT)this->points.Size());
    return this->points[index];
}

//------------------------------------------------------------------------------
/**
    The list replaces the curve's points as it is, so a file that stores them in order does not
    need them put in order again.
*/
void
Curve::SetPoints(const Util::Array<CurvePoint>& points)
{
    this->points = points;
    this->Bake();
}

//------------------------------------------------------------------------------
/**
    The points are kept in the order they come along the domain by whoever changes them, which is
    what the samples and the reads rely on. The editor holds a point it drags between its
    neighbours, so a point cannot be moved past one.
*/
void
Curve::SetPoint(IndexT index, float domain, float value, float inTangent, float outTangent, Interpolation interp)
{
    n_assert(index >= 0 && index < (IndexT)this->points.Size());
    this->points[index] = CurvePoint(domain, value, inTangent, outTangent, interp);
    this->Bake();
}

//------------------------------------------------------------------------------
/**
    A point is put before the first one that comes after it, so the list stays in order. A point
    already sits where the new one would go, the new one is left out and InvalidIndex is the
    answer. The new point starts out running straight to its neighbours, which is what keeps a
    curve that was straight from bending where a point was added.
*/
IndexT
Curve::AddPoint(float domain, float value)
{
    IndexT at = (IndexT)this->points.Size();
    for (IndexT i = 0; i < (IndexT)this->points.Size(); i++)
    {
        if (Math::abs(this->points[i].domain() - domain) <= MinPointSpan)
        {
            return InvalidIndex;
        }
        if (this->points[i].domain() > domain)
        {
            at = i;
            break;
        }
    }

    this->points.Insert(at, CurvePoint(domain, value, 0.0f, 0.0f, CurveInterpolation_Linear));
    this->Bake();
    return at;
}

//------------------------------------------------------------------------------
/**
*/
void
Curve::RemovePoint(IndexT index)
{
    if (index < 0 || index >= (IndexT)this->points.Size())
    {
        return;
    }
    this->points.EraseIndex(index);
    this->Bake();
}

//------------------------------------------------------------------------------
/**
*/
void
Curve::ClearPoints()
{
    this->points.Clear();
    this->Bake();
}

//------------------------------------------------------------------------------
/**
    Each point is given the slope of the line through its neighbours, and the two ends the slope of
    the one neighbour they have. That is what makes a string of points read as one curve that
    passes through all of them.
*/
void
Curve::AutoTangents()
{
    const IndexT num = (IndexT)this->points.Size();
    if (num == 0)
    {
        return;
    }
    if (num == 1)
    {
        this->points[0] = CurvePoint(this->points[0].domain(), this->points[0].value(), 0.0f, 0.0f, this->points[0].interp());
        return;
    }

    for (IndexT i = 0; i < num; i++)
    {
        float slope = 0.0f;
        if (i == 0)
        {
            const float span = this->points[1].domain() - this->points[0].domain();
            slope = span > MinPointSpan ? (this->points[1].value() - this->points[0].value()) / span : 0.0f;
        }
        else if (i == num - 1)
        {
            const float span = this->points[i].domain() - this->points[i - 1].domain();
            slope = span > MinPointSpan ? (this->points[i].value() - this->points[i - 1].value()) / span : 0.0f;
        }
        else
        {
            const float spanBack = this->points[i].domain() - this->points[i - 1].domain();
            const float spanForward = this->points[i + 1].domain() - this->points[i].domain();
            const float slopeBack = spanBack > MinPointSpan ? (this->points[i].value() - this->points[i - 1].value()) / spanBack : 0.0f;
            const float slopeForward = spanForward > MinPointSpan ? (this->points[i + 1].value() - this->points[i].value()) / spanForward : 0.0f;
            slope = (slopeBack + slopeForward) * 0.5f;
        }
        const Interpolation interp = i + 1 < num ? CurveInterpolation_Cubic : this->points[i].interp();
        this->points[i] = CurvePoint(this->points[i].domain(), this->points[i].value(), slope, slope, interp);
    }
    this->Bake();
}

//------------------------------------------------------------------------------
/**
*/
void
Curve::FlattenTangents()
{
    for (IndexT i = 0; i < (IndexT)this->points.Size(); i++)
    {
        this->points[i] = CurvePoint(this->points[i].domain(), this->points[i].value(), 0.0f, 0.0f, this->points[i].interp());
    }
    this->Bake();
}

//------------------------------------------------------------------------------
/**
*/
uint
Curve::GetBakeResolution() const
{
    return this->bakeResolution;
}

//------------------------------------------------------------------------------
/**
*/
void
Curve::SetBakeResolution(uint numSamples)
{
    this->bakeResolution = numSamples;
    this->Bake();
}

//------------------------------------------------------------------------------
/**
    The samples are spread over the domain with the first at its start and the last at its end, so
    reading near an end reads the curve's end value rather than one that was mixed in.
*/
void
Curve::Bake()
{
    this->baked.Clear();
    if (this->bakeResolution == 0)
    {
        return;
    }

    const SizeT num = this->bakeResolution;
    this->baked.Resize(num);
    if (num == 1)
    {
        this->baked[0] = this->SampleExact(this->domainMin);
        return;
    }

    const float span = this->domainMax - this->domainMin;
    for (IndexT i = 0; i < IndexT(num); i++)
    {
        const float t = float(i) / float(IndexT(num) - 1);
        this->baked[i] = this->SampleExact(this->domainMin + span * t);
    }
}

//------------------------------------------------------------------------------
/**
*/
SizeT
Curve::GetNumBakedPoints() const
{
    return this->baked.Size();
}

//------------------------------------------------------------------------------
/**
*/
float
Curve::GetBakedValue(IndexT index) const
{
    n_assert(index >= 0 && index < (IndexT)this->baked.Size());
    return this->baked[index];
}

//------------------------------------------------------------------------------
/**
*/
float
Curve::GetBakedDomain(IndexT index) const
{
    n_assert(index >= 0 && index < (IndexT)this->baked.Size());
    if (this->baked.Size() == 1)
    {
        return this->domainMin;
    }
    const float t = float(index) / float(this->baked.Size() - 1);
    return this->domainMin + (this->domainMax - this->domainMin) * t;
}

//------------------------------------------------------------------------------
/**
    Reading from the table is where the curve is asked for most: which sample the place falls
    between, and how far between them it is. A curve with no table falls back to working the value
    out from the points, so it stays usable before it is baked.
*/
float
Curve::Sample(float domain) const
{
    const IndexT num = IndexT(this->baked.Size());
    if (num == 0)
    {
        return this->SampleExact(domain);
    }
    if (domain <= this->domainMin)
    {
        return this->baked[0];
    }
    if (domain >= this->domainMax)
    {
        return this->baked[num - 1];
    }

    const float span = this->domainMax - this->domainMin;
    const float pos = (domain - this->domainMin) / span * float(num - 1);
    IndexT first = IndexT(pos);
    if (first > num - 1)
    {
        first = num - 1;
    }
    const IndexT second = first + 1 < num ? first + 1 : first;
    return Math::lerp(this->baked[first], this->baked[second], pos - float(first));
}

//------------------------------------------------------------------------------
/**
*/
float
Curve::SampleNormalized(float t) const
{
    return this->Sample(this->domainMin + (this->domainMax - this->domainMin) * Math::clamp(t, 0.0f, 1.0f));
}

//------------------------------------------------------------------------------
/**
    The points are walked to find the pair the place falls between. Between two points the curve
    either holds the first point's value, runs straight to the next, or bends through the tangents.
    A tangent is a slope in value per unit of domain, so it is multiplied by the distance between
    the points before it is used.
*/
float
Curve::SampleExact(float domain) const
{
    const IndexT num = (IndexT)this->points.Size();
    if (num == 0)
    {
        return 0.0f;
    }
    if (num == 1 || domain <= this->points[0].domain())
    {
        return this->points[0].value();
    }
    if (domain >= this->points[num - 1].domain())
    {
        return this->points[num - 1].value();
    }

    IndexT i = 0;
    while (i + 2 < num && this->points[i + 1].domain() < domain)
    {
        i++;
    }

    const CurvePoint& first = this->points[i];
    const CurvePoint& second = this->points[i + 1];
    const float span = second.domain() - first.domain();
    if (span <= MinPointSpan)
    {
        return second.value();
    }
    const float u = (domain - first.domain()) / span;

    if (first.interp() == CurveInterpolation_Constant)
    {
        return first.value();
    }
    if (first.interp() == CurveInterpolation_Cubic)
    {
        const float u2 = u * u;
        const float u3 = u2 * u;
        const float keepFirst = 2.0f * u3 - 3.0f * u2 + 1.0f;
        const float useFirstTangent = u3 - 2.0f * u2 + u;
        const float keepSecond = -2.0f * u3 + 3.0f * u2;
        const float useSecondTangent = u3 - u2;
        return keepFirst * first.value() + useFirstTangent * first.out_tangent() * span +
            keepSecond * second.value() + useSecondTangent * second.in_tangent() * span;
    }
    return Math::lerp(first.value(), second.value(), u);
}

//------------------------------------------------------------------------------
/**
*/
float
Curve::NormalizeValue(float value) const
{
    const float span = this->valueMax - this->valueMin;
    return span > MinPointSpan ? (value - this->valueMin) / span : 0.0f;
}

//------------------------------------------------------------------------------
/**
*/
float
Curve::DenormalizeValue(float normalized) const
{
    return this->valueMin + (this->valueMax - this->valueMin) * normalized;
}

//------------------------------------------------------------------------------
/**
    What the samples reach, which is what a graph of the curve is drawn to fit. Before the curve is
    baked, what the points reach.
*/
float
Curve::GetMinValue() const
{
    float low = this->baked.Size() > 0 ? this->baked[0] : 0.0f;
    for (IndexT i = 1; i < (IndexT)this->baked.Size(); i++)
    {
        low = Math::min(low, this->baked[i]);
    }
    if (this->baked.Size() == 0)
    {
        for (IndexT i = 0; i < (IndexT)this->points.Size(); i++)
        {
            low = Math::min(low, this->points[i].value());
        }
    }
    return low;
}

//------------------------------------------------------------------------------
/**
*/
float
Curve::GetMaxValue() const
{
    float high = this->baked.Size() > 0 ? this->baked[0] : 0.0f;
    for (IndexT i = 1; i < (IndexT)this->baked.Size(); i++)
    {
        high = Math::max(high, this->baked[i]);
    }
    if (this->baked.Size() == 0)
    {
        for (IndexT i = 0; i < (IndexT)this->points.Size(); i++)
        {
            high = Math::max(high, this->points[i].value());
        }
    }
    return high;
}

} // namespace Curves
