//------------------------------------------------------------------------------
//  @file curveeditorpanel.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "neweditor/panels/curveeditorpanel.h"
#include "neweditor/api/editorfeature.h"
#include "neweditor/api/shell.h"
#include "neweditor/console/editorcommands.h"
#include "neweditor/widgets/curvecanvas.h"
#include "neweditor/widgets/filebrowser.h"
#include "neweditor/widgets/filebrowsermodal.h"
#include "curves/curveresource.h"
#include "io/uri.h"
#include "imgui.h"

namespace Editor
{

__ImplementClass(Editor::CurveEditorPanel, 'CRVP', Editor::EditorPanel);

// what a curve file is called, which is what the file dialog lists and what a saved file gets
static const char* const CurveFilter = "*.ncurve";
static const char* const CurveExtension = ".ncurve";
// where the dialog starts for a curve that has no file yet, which is where the authored files live
static const char* const StartDir = "work:";

//------------------------------------------------------------------------------
/**
    The panel starts closed, the panel menu opens it
*/
CurveEditorPanel::CurveEditorPanel() :
    dirty(false)
{
    this->name = "curve";
    this->open = false;
}

//------------------------------------------------------------------------------
/**
*/
CurveEditorPanel::~CurveEditorPanel()
{
    // empty
}

//------------------------------------------------------------------------------
/**
*/
bool
CurveEditorPanel::OnSetup()
{
    this->canvas = CurveCanvas::Create();
    this->curve.SetName("untitled");

    this->core->GetCommands().Register("curve", "curve [new|open <file>|save [<file>]] - work on one curve file from the console",
        Util::Delegate<void(const Util::Array<Util::String>&)>::FromMethod<CurveEditorPanel, &CurveEditorPanel::CommandCurve>(this));

    // The work in this window is not part of a scene, so the exit is told about it on its own
    EditorFeatureRegistry::RegisterUnsavedWork(
        Util::Delegate<void(Util::Array<Util::String>&)>::FromMethod<CurveEditorPanel, &CurveEditorPanel::ListUnsaved>(this),
        Util::Delegate<bool()>::FromMethod<CurveEditorPanel, &CurveEditorPanel::SaveUnsaved>(this));
    return true;
}

//------------------------------------------------------------------------------
/**
    The console goes through the same paths as the buttons, so a script can put a curve in the window
    as well as a person at the keyboard.
*/
void
CurveEditorPanel::CommandCurve(const Util::Array<Util::String>& args)
{
    if (args.IsEmpty())
        return;

    // The command system hands over what comes after the command word, so the verb is the first word
    const Util::String& verb = args[0];
    if (verb == "new")
    {
        this->NewCurve();
        this->SetStatus("new curve");
    }
    else if (verb == "open" && args.Size() > 1)
    {
        this->OpenFile(args[1]);
    }
    else if (verb == "save")
    {
        const Util::String path = args.Size() > 1 ? args[1] : this->filePath;
        if (path.IsEmpty())
        {
            this->SetStatus("no file to save to, use save <file>");
            return;
        }
        this->SaveFile(path);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
CurveEditorPanel::NewCurve()
{
    this->curve.ClearPoints();
    this->curve.SetDomain(0.0f, 1.0f);
    this->curve.SetValueRange(0.0f, 1.0f);
    this->curve.SetName("untitled");
    this->filePath.Clear();
    this->dirty = false;
    this->canvas->ClearSelection();
}

//------------------------------------------------------------------------------
/**
    The file dialog runs this once its own drawing has finished, so the file is read outside the
    panel's drawing. A file that is not a curve leaves the window as it was and says why in the log.
*/
void
CurveEditorPanel::OpenFile(const Util::String& path)
{
    Curves::Curve loaded;
    Util::String error;
    if (!Curves::LoadCurveFile(IO::URI(path), loaded, error))
    {
        this->core->Log(LogMessageType::N_WARNING, error);
        return;
    }

    this->curve = loaded;
    this->filePath = path;
    this->dirty = false;
    this->canvas->ClearSelection();
    this->core->Log(LogMessageType::N_SYSTEM, "Loaded " + path);
}

//------------------------------------------------------------------------------
/**
*/
void
CurveEditorPanel::SaveFile(const Util::String& path)
{
    Util::String error;
    if (!Curves::SaveCurveFile(IO::URI(path), this->curve, error))
    {
        this->core->Log(LogMessageType::N_WARNING, error);
        return;
    }

    this->filePath = path;
    this->dirty = false;
    this->core->Log(LogMessageType::N_SYSTEM, "Saved " + path);
}

//------------------------------------------------------------------------------
/**
*/
void
CurveEditorPanel::ListUnsaved(Util::Array<Util::String>& out)
{
    if (this->dirty)
        out.Append(this->filePath.IsEmpty() ? "curve (not saved)" : this->filePath);
}

//------------------------------------------------------------------------------
/**
    A curve with no file cannot be written without being told where it goes, so it is not saved here.
    Nothing to write is not a failure: the exit asks every feature, and a false from one with no
    changes would stop it saving the others.
*/
bool
CurveEditorPanel::SaveUnsaved()
{
    if (!this->dirty)
    {
        return true;
    }
    if (this->filePath.IsEmpty())
    {
        this->core->Log(LogMessageType::N_WARNING, "The curve has no file yet, save it from the curve editor first");
        return false;
    }

    this->SaveFile(this->filePath);
    return !this->dirty;
}

//------------------------------------------------------------------------------
/**
    The two ends of a span are typed in, so they can end up the wrong way round. A span with nothing
    in it is refused rather than fixed silently, because a curve drawn over nothing is a mistake the
    person should see.
*/
static bool
DrawSpan(const char* label, float& min, float& max)
{
    bool changed = false;
    ImGui::TextUnformatted(label);
    ImGui::SameLine();
    ImGui::PushItemWidth((ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f);
    if (ImGui::DragFloat("##min", &min, 0.01f, 0.0f, 0.0f, "%.2f"))
        changed = true;
    ImGui::SameLine();
    if (ImGui::DragFloat("##max", &max, 0.01f, 0.0f, 0.0f, "%.2f"))
        changed = true;
    ImGui::PopItemWidth();
    return changed;
}

//------------------------------------------------------------------------------
/**
*/
void
CurveEditorPanel::Draw()
{
    ImGui::PushID(this->name.AsCharPtr());

    // --- which curve is in the window, and what can be done with it
    if (this->filePath.IsEmpty())
        ImGui::TextUnformatted("(not saved)");
    else
        ImGui::TextUnformatted(this->filePath.ExtractFileName().AsCharPtr());
    if (this->dirty)
    {
        ImGui::SameLine();
        ImGui::TextDisabled("(changed)");
    }

    ImGui::SameLine();
    if (ImGui::SmallButton("New"))
        this->NewCurve();
    ImGui::SameLine();
    if (ImGui::SmallButton("Open"))
    {
        const Util::String startDir = this->filePath.IsEmpty() ? StartDir : FileBrowser::ParentDir(this->filePath);
        this->core->GetFileBrowserModal()->ShowOpen("Open curve", startDir, CurveFilter,
            Util::Delegate<void(const Util::String&)>::FromMethod<CurveEditorPanel, &CurveEditorPanel::OpenFile>(this));
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Save"))
    {
        if (this->filePath.IsEmpty())
        {
            // a curve that has no file yet has to be told where it goes
            this->core->GetFileBrowserModal()->ShowSave("Save curve", StartDir, this->curve.GetName() + CurveExtension, CurveFilter,
                Util::Delegate<void(const Util::String&)>::FromMethod<CurveEditorPanel, &CurveEditorPanel::SaveFile>(this));
        }
        else
        {
            this->SaveFile(this->filePath);
        }
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Save As"))
    {
        const Util::String startDir = this->filePath.IsEmpty() ? StartDir : FileBrowser::ParentDir(this->filePath);
        const Util::String suggested = this->filePath.IsEmpty() ? this->curve.GetName() + CurveExtension : this->filePath.ExtractFileName();
        this->core->GetFileBrowserModal()->ShowSave("Save curve as", startDir, suggested, CurveFilter,
            Util::Delegate<void(const Util::String&)>::FromMethod<CurveEditorPanel, &CurveEditorPanel::SaveFile>(this));
    }

    ImGui::Separator();

    // --- what the curve covers, and how many samples a game reads from it
    float domainMin = this->curve.GetDomainMin();
    float domainMax = this->curve.GetDomainMax();
    if (DrawSpan("Domain", domainMin, domainMax))
    {
        if (domainMax > domainMin)
        {
            this->curve.SetDomain(domainMin, domainMax);
            this->dirty = true;
        }
        else
            this->SetStatus("the domain needs to end after it starts", 3.0f);
    }

    float valueMin = this->curve.GetValueMin();
    float valueMax = this->curve.GetValueMax();
    if (DrawSpan("Value", valueMin, valueMax))
    {
        if (valueMax > valueMin)
        {
            this->curve.SetValueRange(valueMin, valueMax);
            this->dirty = true;
        }
        else
            this->SetStatus("the value range needs to end above where it starts", 3.0f);
    }

    int bakeResolution = (int)this->curve.GetBakeResolution();
    if (ImGui::DragInt("Samples", &bakeResolution, 1.0f, 2, 4096))
    {
        this->curve.SetBakeResolution((uint)bakeResolution);
        this->dirty = true;
    }

    ImGui::Separator();

    // --- the curve
    if (this->canvas->Draw(this->curve))
        this->dirty = true;

    ImGui::PopID();
}

} // namespace Editor
