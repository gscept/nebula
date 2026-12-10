//------------------------------------------------------------------------------
//  @file curvecanvas.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "neweditor/widgets/curvecanvas.h"
#include "imgui.h"
#include "math/scalar.h"

namespace Editor
{

__ImplementClass(Editor::CurveCanvas, 'CRCV', Core::RefCounted);

// how big the marks on the canvas are drawn, in pixels
static const float PointRadius = 4.0f;
static const float HandleRadius = 3.0f;
// how close to a mark the mouse has to be for the click to belong to it
static const float GrabDistance = 9.0f;
// how close to the end of a span a point has to be for it to be set to that end
static const float SnapDistance = 6.0f;
// how far a tangent handle sticks out from its point, as a part of the domain shown
static const float HandleLength = 0.1f;

//------------------------------------------------------------------------------
/**
*/
CurveCanvas::CurveCanvas() :
    selected(InvalidIndex),
    dragging(InvalidIndex),
    draggingHandle(InvalidIndex),
    dragDomain(0.0f),
    dragValue(0.0f),
    dragTangentValue(0.0f),
    grabDomain(0.0f),
    grabValue(0.0f)
{
    // empty
}

//------------------------------------------------------------------------------
/**
*/
CurveCanvas::~CurveCanvas()
{
    // empty
}

//------------------------------------------------------------------------------
/**
*/
void
CurveCanvas::ClearSelection()
{
    this->selected = InvalidIndex;
    this->dragging = InvalidIndex;
    this->draggingHandle = InvalidIndex;
}

//------------------------------------------------------------------------------
/**
*/
ImVec2
CurveCanvas::ToCanvas(const View& view, float domain, float value)
{
    const float x = (domain - view.domainMin) / view.domainSpan;
    const float y = (value - view.valueMin) / view.valueSpan;
    return ImVec2(view.originX + x * view.width, view.originY + view.height - y * view.height);
}

//------------------------------------------------------------------------------
/**
*/
void
CurveCanvas::ToCurve(const View& view, const ImVec2& at, float& domain, float& value)
{
    const float x = (at.x - view.originX) / view.width;
    const float y = (view.originY + view.height - at.y) / view.height;
    domain = view.domainMin + x * view.domainSpan;
    value = view.valueMin + y * view.valueSpan;
}

//------------------------------------------------------------------------------
/**
*/
float
CurveCanvas::HandleDomainSpan(const View& view, IndexT handle)
{
    const float length = HandleLength * view.domainSpan;
    // the handle in reaches back over the domain, and the slope it carries is measured the same way
    return handle == 0 ? -length : length;
}

//------------------------------------------------------------------------------
/**
*/
ImVec2
CurveCanvas::HandlePos(const View& view, const Curves::Curve& curve, IndexT point, IndexT handle)
{
    const Curves::CurvePoint& at = curve.GetPoint(point);
    const float dx = HandleDomainSpan(view, handle);
    const float tangent = handle == 0 ? at.in_tangent() : at.out_tangent();
    return ToCanvas(view, at.domain() + dx, at.value() + tangent * dx);
}

//------------------------------------------------------------------------------
/**
*/
void
CurveCanvas::PointValueRange(const Curves::Curve& curve, float& low, float& high)
{
    low = 0.0f;
    high = 0.0f;
    bool seen = false;
    for (IndexT i = 0; i < (IndexT)curve.GetNumPoints(); i++)
    {
        const float value = curve.GetPoint(i).value();
        if (!seen)
        {
            low = value;
            high = value;
            seen = true;
        }
        else
        {
            low = Math::min(low, value);
            high = Math::max(high, value);
        }
    }
}

//------------------------------------------------------------------------------
/**
    A point belongs inside the spans the curve says it covers, so a place past an end of a span is
    pulled back to it. A place held near an end is set to that end as well, which is where a hand
    that meant the end usually stops short.
*/
void
CurveCanvas::SnapToSpan(const View& view, const Curves::Curve& curve, float& domain, float& value)
{
    domain = Math::clamp(domain, curve.GetDomainMin(), curve.GetDomainMax());
    value = Math::clamp(value, curve.GetValueMin(), curve.GetValueMax());

    // How close counts is measured in pixels rather than in the curve's own numbers, because that is
    // how far the hand is off, whatever the curve is measured in.
    const ImVec2 at = ToCanvas(view, domain, value);

    const ImVec2 domainLow = ToCanvas(view, curve.GetDomainMin(), value);
    const ImVec2 domainHigh = ToCanvas(view, curve.GetDomainMax(), value);
    if (Math::abs(at.x - domainLow.x) <= SnapDistance)
        domain = curve.GetDomainMin();
    else if (Math::abs(at.x - domainHigh.x) <= SnapDistance)
        domain = curve.GetDomainMax();

    const ImVec2 valueLow = ToCanvas(view, domain, curve.GetValueMin());
    const ImVec2 valueHigh = ToCanvas(view, domain, curve.GetValueMax());
    if (Math::abs(at.y - valueLow.y) <= SnapDistance)
        value = curve.GetValueMin();
    else if (Math::abs(at.y - valueHigh.y) <= SnapDistance)
        value = curve.GetValueMax();
}

//------------------------------------------------------------------------------
/**
    A handle in only matters when the segment that arrives at the point is cubic, and a handle out
    only matters when the segment that leaves it is.
*/
bool
CurveCanvas::IsHandleUsed(const Curves::Curve& curve, IndexT point, IndexT handle)
{
    if (point == InvalidIndex || point >= (IndexT)curve.GetNumPoints())
        return false;
    if (handle == 0)
        return point > 0 && curve.GetPoint(point - 1).interp() == Curves::CurveInterpolation_Cubic;
    return curve.GetPoint(point).interp() == Curves::CurveInterpolation_Cubic;
}

//------------------------------------------------------------------------------
/**
*/
IndexT
CurveCanvas::NearestPoint(const View& view, const Curves::Curve& curve, const ImVec2& at)
{
    IndexT found = InvalidIndex;
    float bestDist = GrabDistance * GrabDistance;
    for (IndexT i = 0; i < (IndexT)curve.GetNumPoints(); i++)
    {
        const Curves::CurvePoint& point = curve.GetPoint(i);
        const ImVec2 pos = ToCanvas(view, point.domain(), point.value());
        const float dx = pos.x - at.x;
        const float dy = pos.y - at.y;
        const float dist = dx * dx + dy * dy;
        if (dist < bestDist)
        {
            bestDist = dist;
            found = i;
        }
    }
    return found;
}

//------------------------------------------------------------------------------
/**
    The handles are only offered for the point that is picked, so a click on a point can never move
    a tangent by mistake.
*/
IndexT
CurveCanvas::NearestHandle(const View& view, const Curves::Curve& curve, const ImVec2& at)
{
    if (view.selectedPoint == InvalidIndex || view.selectedPoint >= (IndexT)curve.GetNumPoints())
        return InvalidIndex;

    IndexT found = InvalidIndex;
    float bestDist = GrabDistance * GrabDistance;
    for (IndexT handle = 0; handle < 2; handle++)
    {
        if (!IsHandleUsed(curve, view.selectedPoint, handle))
            continue;
        const ImVec2 pos = HandlePos(view, curve, view.selectedPoint, handle);
        const float dx = pos.x - at.x;
        const float dy = pos.y - at.y;
        const float dist = dx * dx + dy * dy;
        if (dist < bestDist)
        {
            bestDist = dist;
            found = handle;
        }
    }
    return found;
}

//------------------------------------------------------------------------------
/**
*/
void
CurveCanvas::DrawCanvas(const View& view, const Curves::Curve& curve)
{
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 lo(view.originX, view.originY);
    const ImVec2 hi(view.originX + view.width, view.originY + view.height);

    draw->AddRectFilled(lo, hi, ImGui::GetColorU32(ImGuiCol_PopupBg));
    draw->AddRect(lo, hi, ImGui::GetColorU32(ImGuiCol_Border));

    // one line every tenth of the canvas. The value zero is held out, because a curve that crosses
    // it is read against it
    const ImU32 gridColor = ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.06f));
    for (int step = 1; step < 10; step++)
    {
        const float at = float(step) / 10.0f;
        draw->AddLine(ImVec2(view.originX + at * view.width, view.originY), ImVec2(view.originX + at * view.width, hi.y), gridColor);
        draw->AddLine(ImVec2(view.originX, view.originY + at * view.height), ImVec2(hi.x, view.originY + at * view.height), gridColor);
    }
    if (view.valueMin < 0.0f && view.valueMax > 0.0f)
    {
        const float y = ToCanvas(view, view.domainMin, 0.0f).y;
        draw->AddLine(ImVec2(view.originX, y), ImVec2(hi.x, y), ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.20f)));
    }

    // The ends of the value span are where a dragged point snaps to, so they are drawn when they are
    // not the frame of the canvas itself, which happens when a file holds points outside the span
    if (curve.GetValueMin() > view.valueMin + 0.0001f || curve.GetValueMax() < view.valueMax - 0.0001f)
    {
        const ImU32 spanColor = ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.28f));
        const float low = ToCanvas(view, view.domainMin, curve.GetValueMin()).y;
        const float high = ToCanvas(view, view.domainMin, curve.GetValueMax()).y;
        draw->AddLine(ImVec2(view.originX, low), ImVec2(hi.x, low), spanColor);
        draw->AddLine(ImVec2(view.originX, high), ImVec2(hi.x, high), spanColor);
    }

    // The curve is walked from the points and the tangents, not from the samples, so what is shown
    // is what was written and not what a bake resolution kept of it.
    const int numSteps = Math::max((int)(view.width / 3.0f), 8);
    ImVec2 prev = ToCanvas(view, view.domainMin, curve.SampleExact(view.domainMin));
    for (int step = 1; step <= numSteps; step++)
    {
        const float domain = view.domainMin + view.domainSpan * (float(step) / float(numSteps));
        const ImVec2 at = ToCanvas(view, domain, curve.SampleExact(domain));
        draw->AddLine(prev, at, ImGui::GetColorU32(ImGuiCol_Text), 1.5f);
        prev = at;
    }

    // A tangent only shapes the curve where a cubic segment reaches it, so a handle is only drawn
    // where it does something. Handles are drawn under the marks, so the point stays on top of its
    // own handles.
    if (view.selectedPoint != InvalidIndex && view.selectedPoint < (IndexT)curve.GetNumPoints())
    {
        const ImU32 handleColor = ImGui::GetColorU32(ImGuiCol_TextDisabled);
        const Curves::CurvePoint& point = curve.GetPoint(view.selectedPoint);
        const ImVec2 at = ToCanvas(view, point.domain(), point.value());
        for (IndexT handle = 0; handle < 2; handle++)
        {
            if (!IsHandleUsed(curve, view.selectedPoint, handle))
                continue;
            const ImVec2 handleAt = HandlePos(view, curve, view.selectedPoint, handle);
            draw->AddLine(at, handleAt, handleColor);
            draw->AddCircleFilled(handleAt, HandleRadius, handleColor);
        }
    }

    for (IndexT i = 0; i < (IndexT)curve.GetNumPoints(); i++)
    {
        const Curves::CurvePoint& point = curve.GetPoint(i);
        const ImVec2 at = ToCanvas(view, point.domain(), point.value());
        const bool isSelected = i == view.selectedPoint;
        draw->AddCircleFilled(at, isSelected ? PointRadius + 1.0f : PointRadius,
            ImGui::GetColorU32(isSelected ? ImGuiCol_CheckMark : ImGuiCol_Text));
    }

    // the corners say what the canvas covers, which is what the spans above the canvas are set to
    const ImU32 labelColor = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    const Util::String lowDomain = Util::Format("%.2f", view.domainMin);
    const Util::String highDomain = Util::Format("%.2f", view.domainMin + view.domainSpan);
    const Util::String highValue = Util::Format("%.2f", view.valueMax);
    draw->AddText(ImVec2(view.originX + 4, hi.y - 17), labelColor, lowDomain.AsCharPtr());
    draw->AddText(ImVec2(hi.x - 38, hi.y - 17), labelColor, highDomain.AsCharPtr());
    draw->AddText(ImVec2(view.originX + 4, view.originY + 3), labelColor, highValue.AsCharPtr());
}

//------------------------------------------------------------------------------
/**
    The menu of the picked point. What the curve does after the point is the point's own, the tangents
    belong to the point as well, and a smooth curve is worked out over all points at once because one
    point's tangents depend on its neighbours.
*/
bool
CurveCanvas::DrawPointMenu(Curves::Curve& curve)
{
    if (this->selected == InvalidIndex || this->selected >= (IndexT)curve.GetNumPoints())
        return false;

    bool changed = false;
    if (ImGui::BeginPopup("curve_point"))
    {
        const Curves::CurvePoint& point = curve.GetPoint(this->selected);
        static const char* const Names[] = { "Constant", "Linear", "Cubic" };
        for (int i = 0; i < 3; i++)
        {
            if (ImGui::MenuItem(Names[i], nullptr, point.interp() == (Curves::Interpolation)i))
            {
                curve.SetPoint(this->selected, point.domain(), point.value(), point.in_tangent(), point.out_tangent(), (Curves::Interpolation)i);
                changed = true;
            }
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Flat tangents"))
        {
            curve.FlattenTangents();
            changed = true;
        }
        if (ImGui::MenuItem("Smooth tangents"))
        {
            curve.AutoTangents();
            changed = true;
        }
        if (curve.GetNumPoints() > 2 && ImGui::MenuItem("Delete point"))
        {
            curve.RemovePoint(this->selected);
            this->selected = InvalidIndex;
            changed = true;
        }
        ImGui::EndPopup();
    }
    return changed;
}

//------------------------------------------------------------------------------
/**
    The numbers of the picked point. The domain is kept between the neighbours so the points stay in
    the order they come along the domain, which is what the curve is built from.
*/
bool
CurveCanvas::DrawPointNumbers(Curves::Curve& curve)
{
    if (this->selected == InvalidIndex || this->selected >= (IndexT)curve.GetNumPoints())
    {
        ImGui::TextDisabled("Double click the canvas to add a point, right click a point for its shape");
        return false;
    }

    const IndexT numPoints = (IndexT)curve.GetNumPoints();
    const Curves::CurvePoint& point = curve.GetPoint(this->selected);
    const float lowDomain = this->selected > 0 ? curve.GetPoint(this->selected - 1).domain() : curve.GetDomainMin();
    const float highDomain = this->selected + 1 < numPoints ? curve.GetPoint(this->selected + 1).domain() : curve.GetDomainMax();

    float values[4] = { point.domain(), point.value(), point.in_tangent(), point.out_tangent() };
    const float itemWidth = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 3.0f) * 0.25f;
    ImGui::PushItemWidth(itemWidth);
    bool edited = ImGui::DragFloat("##domain", &values[0], 0.005f, lowDomain, highDomain, "d %.3f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SameLine();
    // a value outside the span the curve is drawn between is pulled back to it, the same way a
    // dragged point is
    edited |= ImGui::DragFloat("##value", &values[1], 0.01f, curve.GetValueMin(), curve.GetValueMax(), "v %.3f", ImGuiSliderFlags_AlwaysClamp);
    // a tangent only shapes the curve where a cubic segment reaches it, from this point or the one
    // before it
    const bool cubicIn = IsHandleUsed(curve, this->selected, 0);
    const bool cubicOut = IsHandleUsed(curve, this->selected, 1);
    ImGui::SameLine();
    ImGui::BeginDisabled(!cubicIn);
    edited |= ImGui::DragFloat("##in", &values[2], 0.01f, 0.0f, 0.0f, "in %.2f");
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!cubicOut);
    edited |= ImGui::DragFloat("##out", &values[3], 0.01f, 0.0f, 0.0f, "out %.2f");
    ImGui::EndDisabled();
    ImGui::PopItemWidth();

    if (edited)
    {
        curve.SetPoint(this->selected, values[0], values[1], values[2], values[3], point.interp());
        return true;
    }
    return false;
}

//------------------------------------------------------------------------------
/**
*/
bool
CurveCanvas::Draw(Curves::Curve& curve)
{
    bool changed = false;

    const float width = Math::max(ImGui::GetContentRegionAvail().x, 64.0f);
    const float height = Math::max(width * 0.45f, 120.0f);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("canvas", ImVec2(width, height));
    const bool hovered = ImGui::IsItemHovered();

    // The canvas covers the domain of the curve. The value span is the one the curve was made for,
    // widened when the points reach past it, so points are never drawn off the canvas.
    View view;
    view.originX = origin.x;
    view.originY = origin.y;
    view.width = width;
    view.height = height;
    view.domainMin = curve.GetDomainMin();
    view.domainSpan = Math::max(curve.GetDomainMax() - view.domainMin, 0.0001f);
    float pointLow, pointHigh;
    PointValueRange(curve, pointLow, pointHigh);
    view.valueMin = Math::min(curve.GetValueMin(), pointLow);
    view.valueMax = Math::max(curve.GetValueMax(), pointHigh);
    if (view.valueMax - view.valueMin < 0.001f)
    {
        // a curve that is flat at one value still needs a span to be drawn in
        view.valueMin = -1.0f;
        view.valueMax = 1.0f;
    }
    view.valueSpan = view.valueMax - view.valueMin;
    view.selectedPoint = this->selected;

    DrawCanvas(view, curve);

    const ImVec2 mouse = ImGui::GetMousePos();

    // a press says what a drag moves: a handle of the picked point first, then the point under the
    // mouse, then nothing at all
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        this->draggingHandle = NearestHandle(view, curve, mouse);
        if (this->draggingHandle != InvalidIndex)
        {
            // what the handle carries, and what was under the mouse, are remembered so the drag can
            // be worked out from where it started on every frame
            this->dragging = this->selected;
            const Curves::CurvePoint& point = curve.GetPoint(this->selected);
            this->dragTangentValue = this->draggingHandle == 0 ? point.in_tangent() : point.out_tangent();
            ToCurve(view, mouse, this->grabDomain, this->grabValue);
        }
        else
        {
            this->dragging = NearestPoint(view, curve, mouse);
            if (this->dragging != InvalidIndex)
            {
                this->selected = this->dragging;
                const Curves::CurvePoint& point = curve.GetPoint(this->dragging);
                this->dragDomain = point.domain();
                this->dragValue = point.value();
                ToCurve(view, mouse, this->grabDomain, this->grabValue);
            }
        }
    }

    if (this->dragging != InvalidIndex && ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
        this->dragging < (IndexT)curve.GetNumPoints())
    {
        float domain, value;
        ToCurve(view, mouse, domain, value);

        const Curves::CurvePoint& point = curve.GetPoint(this->dragging);
        if (this->draggingHandle != InvalidIndex)
        {
            // A handle is moved by how far the mouse has moved above or below where it was grabbed,
            // over how far the handle sticks out, which is the slope the tangent holds. The slope is
            // worked out from the tangent the handle had when the drag began rather than from the one
            // it has now: reading the current one adds the mouse's whole distance again every frame
            // and the handle runs away from the cursor.
            const float dx = HandleDomainSpan(view, this->draggingHandle);
            const float tangent = this->dragTangentValue + (value - this->grabValue) / dx;
            float inTangent = this->draggingHandle == 0 ? tangent : point.in_tangent();
            float outTangent = this->draggingHandle == 1 ? tangent : point.out_tangent();

            // The two handles of a point that the curve runs through without a corner carry the same
            // slope, so with Shift or Ctrl held the slope the grabbed handle is given goes to the
            // other handle too. The handles are drawn on opposite sides of the point, so the other
            // one moves away from the mouse: dragging the right side up sends the left side down.
            const ImGuiIO& io = ImGui::GetIO();
            if (io.KeyShift || io.KeyCtrl)
            {
                inTangent = tangent;
                outTangent = tangent;
            }

            curve.SetPoint(this->dragging, point.domain(), point.value(), inTangent, outTangent, point.interp());
            changed = true;
        }
        else
        {
            // the drag works from where it was grabbed, so the point does not jump when the grab
            // misses its centre
            domain = this->dragDomain + (domain - this->grabDomain);
            value = this->dragValue + (value - this->grabValue);

            // a point never leaves the spans the curve covers, and close to the end of one it goes
            // to that end
            SnapToSpan(view, curve, domain, value);

            // a point stays between its neighbours, the points are read in the order they come along
            // the domain
            if (this->dragging > 0)
                domain = Math::max(domain, curve.GetPoint(this->dragging - 1).domain());
            if (this->dragging + 1 < (IndexT)curve.GetNumPoints())
                domain = Math::min(domain, curve.GetPoint(this->dragging + 1).domain());

            curve.SetPoint(this->dragging, domain, value, point.in_tangent(), point.out_tangent(), point.interp());
            changed = true;
        }
    }

    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
    {
        this->dragging = InvalidIndex;
        this->draggingHandle = InvalidIndex;
    }

    // a double click on the canvas puts a point where the canvas was empty
    if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && NearestPoint(view, curve, mouse) == InvalidIndex)
    {
        float domain, value;
        ToCurve(view, mouse, domain, value);
        SnapToSpan(view, curve, domain, value);
        this->selected = curve.AddPoint(domain, value);
        changed = true;
    }

    // a right click on a point opens its menu
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
    {
        const IndexT point = NearestPoint(view, curve, mouse);
        if (point != InvalidIndex)
        {
            this->selected = point;
            ImGui::OpenPopup("curve_point");
        }
    }
    changed |= this->DrawPointMenu(curve);
    changed |= this->DrawPointNumbers(curve);

    return changed;
}

} // namespace Editor
