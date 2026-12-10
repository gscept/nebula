#pragma once
//------------------------------------------------------------------------------
/**
    @class Editor::CurveCanvas

    A canvas that shows one curve and lets the points of it be moved with the mouse.

    The curve is drawn as it was written: the canvas shows the points and their tangents, not the
    samples the runtime reads. The canvas covers the domain and the value span the curve says it
    has, so the grid the curve is drawn on is the one the curve was made for.

    What the mouse does:

    Drag a point        moves it. Its place along the domain is kept between its neighbours.
    Drag a handle       changes one tangent of the point that is picked, and the point stays put.
                        With Shift or Ctrl held, the other handle moves with it and the other way
                        round, so the curve runs through the point without a corner.
    Double click        puts a point there.
    Right click a point picks how the curve goes on from it, flattens or smooths its tangents, or
                        takes the point away.

    The canvas remembers which point is picked and what is being dragged, which is why it is a class
    kept between frames rather than a function called once.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "core/ptr.h"
#include "core/refcounted.h"
#include "curves/curve.h"
#include "imgui.h"

namespace Editor
{

class CurveCanvas final : public Core::RefCounted
{
    __DeclareClass(CurveCanvas)
public:
    CurveCanvas();
    virtual ~CurveCanvas();

    /// Draw the curve and handle the mouse on it. Returns true when the user changed the curve.
    bool Draw(Curves::Curve& curve);

    /// Forget the picked point, for when the curve being edited is swapped for another
    void ClearSelection();

private:
    /// where the canvas is this frame, and how the curve's numbers map onto its pixels
    struct View
    {
        float originX;
        float originY;
        float width;
        float height;
        float domainMin;
        float domainSpan;
        float valueMin;
        float valueMax;
        float valueSpan;
        /// the point whose tangent handles are shown, InvalidIndex for none
        IndexT selectedPoint;
    };

    /// the pixel place of a domain and a value
    static ImVec2 ToCanvas(const View& view, float domain, float value);
    /// the domain and value of a pixel place
    static void ToCurve(const View& view, const ImVec2& at, float& domain, float& value);

    /// how far a handle sticks out along the domain, signed: the one in reaches back, the one out
    /// reaches forward
    static float HandleDomainSpan(const View& view, IndexT handle);
    /// the pixel place of one tangent handle of a point
    static ImVec2 HandlePos(const View& view, const Curves::Curve& curve, IndexT point, IndexT handle);

    /// the lowest and the highest value the points reach
    static void PointValueRange(const Curves::Curve& curve, float& low, float& high);
    /// put a place back inside the spans the curve covers. Near an end of a span the place is set to
    /// that end, which is what makes a curve that runs the whole span come out exact
    static void SnapToSpan(const View& view, const Curves::Curve& curve, float& domain, float& value);
    /// true when the tangent handle of a point shapes the curve, which needs a cubic segment that
    /// reaches the point
    static bool IsHandleUsed(const Curves::Curve& curve, IndexT point, IndexT handle);

    /// the point whose mark is closest to the mouse, or InvalidIndex when none is close enough
    static IndexT NearestPoint(const View& view, const Curves::Curve& curve, const ImVec2& at);
    /// the tangent handle of the picked point closest to the mouse, InvalidIndex when none is close
    /// enough, 0 for the handle in, 1 for the handle out
    static IndexT NearestHandle(const View& view, const Curves::Curve& curve, const ImVec2& at);

    /// the frame, the grid, the curve, its points and the handles of the picked one
    static void DrawCanvas(const View& view, const Curves::Curve& curve);

    /// the menu that opens on a right click, which shapes the picked point
    bool DrawPointMenu(Curves::Curve& curve);
    /// the number boxes for the picked point, under the canvas
    bool DrawPointNumbers(Curves::Curve& curve);

    /// the point picked, or InvalidIndex
    IndexT selected;
    /// the point being dragged, or InvalidIndex
    IndexT dragging;
    /// the handle being dragged: InvalidIndex for none, 0 for the one in, 1 for the one out
    IndexT draggingHandle;
    /// where the dragged point was when the drag began
    float dragDomain;
    float dragValue;
    /// the tangent of the handle that was grabbed, as it was when the drag began
    float dragTangentValue;
    /// the place under the mouse when the drag began, so the point does not jump to the mouse
    float grabDomain;
    float grabValue;
};

} // namespace Editor
