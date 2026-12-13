#pragma once
//------------------------------------------------------------------------------
/**
    @class Editor::CurveEditorPanel

    A window for one curve file: the points are moved on a canvas, the spans the curve covers are
    typed in, and the file is read and written.

    A curve file holds one curve, so the panel shows one curve at a time. Opening another file puts
    that curve in the same window, which is what a file browser does with a text file.

    The curve here is worked on while the window is open and only reaches the disk when Save is
    pressed, so the panel says when what is on screen is not what is in the file.

    The samples a game reads are made from the points when the file is loaded, so the panel sets how
    many there are, but shows the curve from its points.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "neweditor/core/editorpanel.h"
#include "core/ptr.h"
#include "curves/curve.h"
#include "util/string.h"

namespace Editor
{

class CurveCanvas;

class CurveEditorPanel final : public EditorPanel
{
    __DeclareClass(CurveEditorPanel)
public:
    CurveEditorPanel();
    virtual ~CurveEditorPanel();

    void Draw() override;

protected:
    bool OnSetup() override;

private:
    /// curve [new|open <file>|save [<file>]] - work with one curve file from the console
    void CommandCurve(const Util::Array<Util::String>& args);

    /// put the curve of this file in the window. The file dialog runs this once it has finished
    /// drawing, so the read happens outside the panel's own drawing.
    void OpenFile(const Util::String& path);
    /// write the curve in the window to this file
    void SaveFile(const Util::String& path);
    /// start a curve that has no file
    void NewCurve();
    /// what the window holds that is not in a file yet, which the exit asks about
    void ListUnsaved(Util::Array<Util::String>& out);
    /// write that work to its file. True when there is nothing to write, false when it could not be written or the file is not known
    bool SaveUnsaved();

    /// the curve being worked on
    Curves::Curve curve;
    /// the canvas that draws it
    Ptr<CurveCanvas> canvas;
    /// the file the curve came from, empty for a curve that was made here
    Util::String filePath;
    /// true when the curve on screen is not the one in the file
    bool dirty;
};

} // namespace Editor
