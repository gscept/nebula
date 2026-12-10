#pragma once
//------------------------------------------------------------------------------
/**
    @class Curves::Curve

    A curve that gives one value for every place along its domain, and the samples the runtime
    reads from it.

    The curve is authored as points along the domain: where the point is, what the value is there,
    and how steep the curve is as it arrives at and leaves the point. Between two points the curve
    holds its value, runs straight to the next point, or bends through the tangents, per point.

    What is asked for is read from a table of samples that is made once, when the curve is made:
    a sample for each of a number of places spread over the domain. Reading is then two reads and a
    mix between them. The exact value between the points can still be asked for, which walks the
    points and their tangents instead, and that is what the table is made from.

    The domain and the value each have a span of their own. Both go from 0 to 1 unless the curve is
    told otherwise, which is what lets one curve describe a fade over a lifetime and another a
    speed over a distance.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "core/types.h"
#include "math/scalar.h"
#include "util/array.h"
#include "util/string.h"
#include "flat/curves/curveresource.h"

namespace Curves
{

/// how the curve moves on from one point to the next, the same codes the file uses
typedef CurveInterpolation Interpolation;

//------------------------------------------------------------------------------
/**
    @class Curves::Curve

    One authored curve and the samples baked from it. A curve without points has the value zero
    everywhere.
*/
class Curve
{
public:
    /// constructor, a curve over 0..1 with no points
    Curve();

    /// where the curve starts along its domain
    float GetDomainMin() const;
    /// where the curve stops along its domain
    float GetDomainMax() const;
    /// the lowest value the curve is drawn between
    float GetValueMin() const;
    /// the highest value the curve is drawn between
    float GetValueMax() const;
    /// set the domain the curve covers. The samples are made again
    void SetDomain(float min, float max);
    /// set the values the curve is drawn between. This only says what the curve spans, the points
    /// keep their values
    void SetValueRange(float min, float max);

    /// what the curve is called, which is how a tool shows it. A curve made by hand has no name
    const Util::String& GetName() const;
    /// set what a tool shows as the curve's name
    void SetName(const Util::String& name);
    /// returns the number of points the curve is drawn through
    SizeT GetNumPoints() const;
    /// the point at index, counted from where the curve starts
    const CurvePoint& GetPoint(IndexT index) const;
    /// replace all points at once, in the order they come along the domain. The samples are made
    /// once, which is what loading a file wants
    void SetPoints(const Util::Array<CurvePoint>& points);
    /// change one point. The samples are made again
    void SetPoint(IndexT index, float domain, float value, float inTangent, float outTangent, Interpolation interp);
    /// add a point before the first one that comes after it, so the points stay in order. Returns
    /// where the point ended up, or InvalidIndex when a point already sits there
    IndexT AddPoint(float domain, float value);
    /// take the point at index away. The samples are made again
    void RemovePoint(IndexT index);
    /// take all points away, which leaves a curve that is zero everywhere
    void ClearPoints();
    /// point every tangent along the curve through its neighbours, and let the curve bend through
    /// them, which is how a curve of points looks when no tangent was set by hand
    void AutoTangents();
    /// make every tangent flat, which is how a point sits level
    void FlattenTangents();

    /// how many samples the curve is baked into
    uint GetBakeResolution() const;
    /// set how many samples the curve is baked into, and make them again
    void SetBakeResolution(uint numSamples);
    /// read the curve over its domain into the sample table. The table holds one sample for each of
    /// a number of places spread over the domain, starting at the first and ending at the last
    void Bake();

    /// returns the number of samples the curve holds
    SizeT GetNumBakedPoints() const;
    /// the value of the sample at index, in the curve's own values
    float GetBakedValue(IndexT index) const;
    /// where along the domain the sample at index sits
    float GetBakedDomain(IndexT index) const;

    /// the value at a place on the domain, read from the samples. Before the domain the curve keeps
    /// its first value, after it the last one
    float Sample(float domain) const;
    /// the value at a place along the curve, where 0 is where the domain starts and 1 where it ends
    float SampleNormalized(float t) const;
    /// the value at a place on the domain, worked out from the points and their tangents instead of
    /// from the samples. This is what the samples are made from
    float SampleExact(float domain) const;
    /// a value of the curve as 0..1 of the value range it is drawn between
    float NormalizeValue(float value) const;
    /// a 0..1 value of the curve's range as a value in the curve's own units
    float DenormalizeValue(float normalized) const;
    /// the lowest value the samples reach
    float GetMinValue() const;
    /// the highest value the samples reach
    float GetMaxValue() const;

private:
    /// what a tool shows the curve as
    Util::String name;
    /// where the domain starts and stops
    float domainMin;
    float domainMax;
    /// what the curve is drawn between
    float valueMin;
    float valueMax;
    /// how many samples the curve is baked into
    uint bakeResolution;
    /// the points the curve is drawn through, in the order they come along the domain
    Util::Array<CurvePoint> points;
    /// the curve read over its domain, one value per sample
    Util::Array<float> baked;
};

} // namespace Curves
