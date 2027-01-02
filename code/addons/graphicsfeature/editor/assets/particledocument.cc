//------------------------------------------------------------------------------
//  @file particledocument.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "application/stdneb.h"
#include "graphicsfeature/editor/assets/particledocument.h"

#if WITH_NEBULA_EDITOR
#include "graphicsfeature/editor/assets/assetpreview.h"
#include "editorassets/asseteditorpanel.h"
#include "editorassets/assetfield.h"
#include "neweditor/model/editcommand.h"
#include "neweditor/model/editcommandmanager.h"
#include "neweditor/api/shell.h"
#include "particles/particlecontext.h"
#include "particles/particleresource.h"
#include "models/modelcontext.h"
#include "visibility/visibilitycontext.h"
#include "resources/resourceserver.h"
#include "io/ioserver.h"
#include "nflatbuffer/flatbufferinterface.h"
#include "toolkitutil/asset/assetpackager.h"
#include "dynui/imguicontext.h"

namespace GraphicsFeature
{

__ImplementClass(GraphicsFeature::ParticleDocument, 'GPAD', Editor::AssetDocument);

//------------------------------------------------------------------------------
/**
    The emitters changed from one state to another, both kept as serialized work files
*/
class SetParticleWorkCommand : public Editor::EditCommand
{
    __DeclareClass(SetParticleWorkCommand)
public:
    const char* Name() const override { return "Edit particle effect"; }
    bool Execute() override
    {
        this->document->ApplyWork(this->newWork);
        return true;
    }
    bool Unexecute() override
    {
        this->document->ApplyWork(this->oldWork);
        return true;
    }

    Ptr<ParticleDocument> document;
    Util::Blob oldWork;
    Util::Blob newWork;
};
__ImplementClass(GraphicsFeature::SetParticleWorkCommand, 'GPWC', Editor::EditCommand);

//------------------------------------------------------------------------------
/**
    With the work file's identifier, so the file says what it is
*/
static Util::Blob
SerializeWork(const ToolkitUtil::ParticleWorkT& work)
{
    flatbuffers::FlatBufferBuilder builder(4096);
    ToolkitUtil::FinishParticleWorkBuffer(builder, ToolkitUtil::ParticleWork::Pack(builder, &work));
    return Util::Blob(builder.GetBufferPointer(), builder.GetSize());
}

//------------------------------------------------------------------------------
/**
*/
static bool
WriteWorkFile(const IO::URI& workFile, const ToolkitUtil::ParticleWorkT& work, Util::String& outError)
{
    Util::Blob data = SerializeWork(work);
    Ptr<IO::Stream> stream = IO::CreateStream(workFile);
    stream->SetAccessMode(IO::Stream::AccessMode::WriteAccess);
    if (!stream->Open())
    {
        outError.Format("could not write '%s'", workFile.LocalPath().AsCharPtr());
        return false;
    }
    stream->Write(data.GetPtr(), data.Size());
    stream->Close();
    return true;
}

//------------------------------------------------------------------------------
/**
*/
static std::unique_ptr<Render::ParticleCurveT>
ConstantCurve(float value)
{
    auto curve = std::make_unique<Render::ParticleCurveT>();
    curve->keys.push_back(Render::ParticleCurveKey(0.0f, value, 0.0f, 0.0f, Render::ParticleCurveInterp_Linear));
    return curve;
}

//------------------------------------------------------------------------------
/**
    An emitter spraying a soft column of particles up out of a point, which fade out at the end
*/
static std::unique_ptr<ToolkitUtil::ParticleEmitterWorkT>
DefaultEmitter(const Util::String& name)
{
    auto item = std::make_unique<ToolkitUtil::ParticleEmitterWorkT>();
    item->emitter = std::make_unique<Render::ParticleEmitterT>();
    Render::ParticleEmitterT& emitter = *item->emitter;
    emitter.name = name;
    emitter.rotation = Math::quat();
    emitter.material = "system:particle_unlit:mat";
    emitter.duration = 2.0f;
    emitter.spawn_rate = ConstantCurve(20.0f);
    emitter.shape_size = Math::vec3(0.5f);
    emitter.lifetime = Render::ParticleRange(1.0f, 2.0f);
    emitter.size = Render::ParticleRange2(Flat::Vec2(0.2f, 0.2f), Flat::Vec2(0.2f, 0.2f));
    emitter.mass = Render::ParticleRange(1.0f, 1.0f);
    emitter.color = Render::ParticleColorRange(Flat::Vec4(1.0f, 1.0f, 1.0f, 1.0f), Flat::Vec4(1.0f, 1.0f, 1.0f, 1.0f));
    emitter.speed = Render::ParticleRange(1.0f, 2.0f);
    emitter.velocity_axis = Math::vec3(0.0f, 1.0f, 0.0f);
    emitter.vortex_axis = Math::vec3(0.0f, 1.0f, 0.0f);
    emitter.facing_axis = Math::vec3(0.0f, 1.0f, 0.0f);
    emitter.alpha_over_life = std::make_unique<Render::ParticleCurveT>();
    emitter.alpha_over_life->keys.push_back(Render::ParticleCurveKey(0.0f, 1.0f, 0.0f, 0.0f, Render::ParticleCurveInterp_Linear));
    emitter.alpha_over_life->keys.push_back(Render::ParticleCurveKey(0.7f, 1.0f, 0.0f, 0.0f, Render::ParticleCurveInterp_Linear));
    emitter.alpha_over_life->keys.push_back(Render::ParticleCurveKey(1.0f, 0.0f, 0.0f, 0.0f, Render::ParticleCurveInterp_Linear));
    return item;
}

//------------------------------------------------------------------------------
/**
    A text field for a string of the work file
*/
static bool
StringField(const char* label, Util::String& value)
{
    char buffer[256];
    value.CopyToBuffer(buffer, sizeof(buffer));
    if (ImGui::InputText(label, buffer, sizeof(buffer)))
    {
        value = buffer;
        return true;
    }
    return false;
}

//------------------------------------------------------------------------------
/**
    A combo over the names of an enum of the effect file
*/
template <typename ENUM>
static bool
EnumField(const char* label, ENUM& value, const char* const* names, int count)
{
    int index = (int)value;
    if (ImGui::Combo(label, &index, names, count))
    {
        value = (ENUM)index;
        return true;
    }
    return false;
}

//------------------------------------------------------------------------------
/**
*/
ParticleDocument::ParticleDocument() :
    resource(Resources::InvalidResourceId),
    previewObject(Graphics::InvalidGraphicsEntityId),
    selected(0),
    shown(false),
    paused(false),
    uncommitted(false),
    pendingEmitter(InvalidIndex),
    hasPendingAsset(false)
{
    // empty
}

//------------------------------------------------------------------------------
/**
*/
ParticleDocument::~ParticleDocument()
{
    // empty
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleDocument::OpenAsset(const IO::Path& asset)
{
    Ptr<ParticleDocument> document = ParticleDocument::Create();
    document->asset = asset;
    Editor::AssetEditorPanel::Open(document.upcast<Editor::AssetDocument>());
}

//------------------------------------------------------------------------------
/**
*/
bool
ParticleDocument::CreateAsset(const IO::Path& asset, const IO::URI& workFile, const Util::String& variant, Util::String& outError)
{
    ToolkitUtil::ParticleWorkT work;
    work.emitters.push_back(DefaultEmitter("emitter"));
    return WriteWorkFile(workFile, work, outError);
}

//------------------------------------------------------------------------------
/**
*/
bool
ParticleDocument::CanSave() const
{
    return true;
}

//------------------------------------------------------------------------------
/**
    The effect is loaded the way the scene loads it, so the level's instances are the same effect
    and show the changes too
*/
bool
ParticleDocument::OnOpen()
{
    if (!Resources::ResourceServer::Instance()->HasStreamLoader(this->asset))
    {
        return false;
    }
    Util::String error;
    if (!this->ReadWorkFile(error))
    {
        this->SetFailed(error);
        return true;
    }

    Ptr<ParticleDocument> self = this;
    this->resource = Resources::CreateResource(this->asset, "editor",
        [self](Resources::ResourceId id)
        {
            self->Loaded(id);
        },
        [self](Resources::ResourceId id)
        {
            self->SetFailed("the particle effect could not be loaded");
        });
    return true;
}

//------------------------------------------------------------------------------
/**
*/
bool
ParticleDocument::ReadWorkFile(Util::String& outError)
{
    const IO::URI workFile = this->asset.WorkURI("assets");
    Ptr<IO::Stream> stream = IO::CreateStream(workFile);
    stream->SetAccessMode(IO::Stream::AccessMode::ReadAccess);
    if (!stream->Open())
    {
        outError.Format("'%s' can't be read", workFile.LocalPath().AsCharPtr());
        return false;
    }
    const uint8_t* data = (const uint8_t*)stream->MemoryMap();
    const SizeT size = (SizeT)stream->GetSize();
    // a work file written without its identifier is still one when its tables check out
    flatbuffers::Verifier verifier(data, size);
    const bool valid = size >= 8 && verifier.VerifyBuffer<ToolkitUtil::ParticleWork>(nullptr);
    if (valid)
    {
        this->work = ToolkitUtil::ParticleWorkT();
        Flat::FlatbufferInterface::DeserializeFlatbuffer<ToolkitUtil::ParticleWork>(this->work, data);
    }
    stream->MemoryUnmap();
    stream->Close();
    if (!valid)
    {
        outError.Format("'%s' is not a particle effect", workFile.LocalPath().AsCharPtr());
        return false;
    }

    // an emitter the work file has without its settings starts from the defaults
    for (auto& item : this->work.emitters)
    {
        if (item->emitter == nullptr)
        {
            item->emitter = std::move(DefaultEmitter("emitter")->emitter);
        }
    }
    this->committed = SerializeWork(this->work);
    this->views.Clear();
    this->views.Resize((SizeT)this->work.emitters.size());
    this->selected = Math::min(this->selected, (IndexT)this->work.emitters.size() - 1);
    return true;
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleDocument::Loaded(Resources::ResourceId id)
{
    if (this->IsClosed())
    {
        return;
    }
    this->resource = id;

    AssetPreview* preview = AssetPreview::Get();
    if (preview != nullptr)
    {
        this->previewObject = Graphics::CreateEntity();
        Particles::ParticleContext::RegisterEntity(this->previewObject);
        Particles::ParticleContext::Setup(this->previewObject, this->asset, this->shown ? AssetPreview::Stage : 0);
        Particles::ParticleContext::SetSpeed(this->previewObject, this->work.preview_speed);
        Particles::ParticleContext::Play(this->previewObject, Particles::ParticleContext::RestartIfPlaying);
        this->previewCamera.Frame(Math::bbox(Math::point(0.0f, 1.0f, 0.0f), Math::vector(1.5f)));
    }
    this->SetReady();
}

//------------------------------------------------------------------------------
/**
    The preview is let go of the way a level lets go of an effect, after the frame, since the
    frame's particle jobs may still read it
*/
void
ParticleDocument::OnClose()
{
    if (this->previewObject != Graphics::InvalidGraphicsEntityId)
    {
        if (Visibility::ObservableContext::IsEntityRegistered(this->previewObject))
        {
            Visibility::ObservableContext::DeregisterEntity(this->previewObject);
        }
        if (Models::ModelContext::IsEntityRegistered(this->previewObject))
        {
            Models::ModelContext::DeregisterEntity(this->previewObject);
        }
        if (Particles::ParticleContext::IsEntityRegistered(this->previewObject))
        {
            Particles::ParticleContext::DeregisterEntity(this->previewObject);
        }
        Graphics::DestroyEntity(this->previewObject);
        this->previewObject = Graphics::InvalidGraphicsEntityId;
    }
    if (this->resource != Resources::InvalidResourceId)
    {
        Resources::DiscardResource(this->resource);
        this->resource = Resources::InvalidResourceId;
    }
    if (this->shown)
    {
        AssetPreview* preview = AssetPreview::Peek();
        if (preview != nullptr)
        {
            preview->Hide();
        }
    }
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleDocument::OnShown(bool shown)
{
    this->shown = shown;
    if (this->previewObject != Graphics::InvalidGraphicsEntityId)
    {
        Particles::ParticleContext::SetStageMask(this->previewObject, shown ? AssetPreview::Stage : 0);
    }
    if (!shown)
    {
        AssetPreview* preview = AssetPreview::Peek();
        if (preview != nullptr)
        {
            preview->Hide();
        }
    }
}

//------------------------------------------------------------------------------
/**
*/
bool
ParticleDocument::OnEditAction(Editor::EditAction action)
{
    if (this->selected < 0 || this->selected >= (IndexT)this->work.emitters.size())
    {
        return false;
    }
    if (action == Editor::EditAction::Duplicate)
    {
        auto copy = std::make_unique<ToolkitUtil::ParticleEmitterWorkT>(*this->work.emitters[this->selected]);
        copy->emitter->name = copy->emitter->name + " copy";
        this->work.emitters.insert(this->work.emitters.begin() + this->selected + 1, std::move(copy));
        this->views.Insert(this->selected + 1, CurveViews());
        this->selected++;
        this->Changed();
        this->Commit();
        return true;
    }
    if (action == Editor::EditAction::Delete)
    {
        this->work.emitters.erase(this->work.emitters.begin() + this->selected);
        this->views.EraseIndex(this->selected);
        this->selected = Math::max(0, Math::min(this->selected, (IndexT)this->work.emitters.size() - 1));
        this->Changed();
        this->Commit();
        return true;
    }
    return false;
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleDocument::ApplyWork(const Util::Blob& work)
{
    this->work = ToolkitUtil::ParticleWorkT();
    Flat::FlatbufferInterface::DeserializeFlatbuffer<ToolkitUtil::ParticleWork>(this->work, (const uint8_t*)work.GetPtr());
    this->committed = work;
    this->uncommitted = false;
    if (this->views.Size() != (SizeT)this->work.emitters.size())
    {
        this->views.Resize((SizeT)this->work.emitters.size());
    }
    this->selected = Math::max(0, Math::min(this->selected, (IndexT)this->work.emitters.size() - 1));
    this->ShowEffect();
}

//------------------------------------------------------------------------------
/**
    The effect is replaced from the next frame on, with the solo emitters only when there are any
*/
void
ParticleDocument::ShowEffect()
{
    if (this->resource == Resources::InvalidResourceId || !this->IsReady())
    {
        return;
    }
    const Util::Blob effect = ToolkitUtil::ParticleExportBuffer(this->work, true);
    Util::String error;
    if (!Particles::ParticleResourceReplace(this->resource, effect.GetPtr(), (SizeT)effect.Size(), "editor", error) && this->shell != nullptr)
    {
        this->shell->Log(Editor::LogMessageType::N_WARNING, Util::Format("The particle effect could not be shown: %s", error.AsCharPtr()));
    }
    if (this->previewObject != Graphics::InvalidGraphicsEntityId)
    {
        Particles::ParticleContext::SetSpeed(this->previewObject, this->paused ? 0.0f : this->work.preview_speed);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleDocument::Changed()
{
    this->uncommitted = true;
    this->ShowEffect();
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleDocument::Commit()
{
    if (!this->uncommitted)
    {
        return;
    }
    this->uncommitted = false;
    Ptr<SetParticleWorkCommand> command = SetParticleWorkCommand::Create();
    command->document = this;
    command->oldWork = this->committed;
    command->newWork = SerializeWork(this->work);
    this->commands->Execute(command.upcast<Editor::EditCommand>());
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleDocument::RunPendingAsset()
{
    if (!this->hasPendingAsset)
    {
        return;
    }
    this->hasPendingAsset = false;
    if (this->pendingEmitter < 0 || this->pendingEmitter >= (IndexT)this->work.emitters.size())
    {
        return;
    }
    Render::ParticleEmitterT& emitter = *this->work.emitters[this->pendingEmitter]->emitter;
    Util::String& field = this->pendingField == "mesh" ? emitter.mesh : emitter.material;
    const Util::String value = this->pendingAsset.IsEmpty() ? Util::String() : this->pendingAsset.AsString();
    if (field == value)
    {
        return;
    }
    field = value;
    this->Changed();
    this->Commit();
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleDocument::Draw()
{
    this->RunPendingAsset();
    this->DrawToolbar();
    ImGui::Separator();

    // a table cell has no height of its own, so both columns get what is left of the window
    const float height = Math::max(ImGui::GetContentRegionAvail().y, 64.0f);
    if (ImGui::BeginTable("particle", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV))
    {
        ImGui::TableNextColumn();
        AssetPreview* preview = AssetPreview::Get();
        if (preview != nullptr)
        {
            preview->Draw(this->previewCamera, ImVec2(ImGui::GetContentRegionAvail().x, height),
                [this](ImDrawList* drawList, const Math::mat4& viewProjection, const ImVec2& min, const ImVec2& max)
                {
                    this->DrawShape(drawList, viewProjection, min, max);
                });
        }
        else
        {
            ImGui::TextDisabled("The preview could not be made");
        }

        ImGui::TableNextColumn();
        if (ImGui::BeginChild("emitters", ImVec2(0.0f, height)))
        {
            this->DrawEmitters();
            if (this->selected >= 0 && this->selected < (IndexT)this->work.emitters.size())
            {
                ImGui::Separator();
                this->DrawEmitter(*this->work.emitters[this->selected], this->selected);
            }
        }
        ImGui::EndChild();
        ImGui::EndTable();
    }

    // a change becomes a command once nothing is held, a drag is one change
    if (this->uncommitted && !ImGui::IsAnyItemActive())
    {
        this->Commit();
    }
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleDocument::DrawToolbar()
{
    const bool live = this->previewObject != Graphics::InvalidGraphicsEntityId;
    ImGui::BeginDisabled(!live);
    if (ImGui::Button("Restart"))
    {
        Particles::ParticleContext::Play(this->previewObject, Particles::ParticleContext::RestartIfPlaying);
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("Hold", &this->paused))
    {
        Particles::ParticleContext::SetSpeed(this->previewObject, this->paused ? 0.0f : this->work.preview_speed);
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120.0f);
    if (ImGui::SliderFloat("speed", &this->work.preview_speed, 0.05f, 4.0f, "%.2fx", ImGuiSliderFlags_Logarithmic))
    {
        Particles::ParticleContext::SetSpeed(this->previewObject, this->paused ? 0.0f : this->work.preview_speed);
        this->uncommitted = true;
    }
    ImGui::SetItemTooltip("How fast the preview plays, kept with the effect");
    if (live)
    {
        ImGui::SameLine();
        ImGui::TextDisabled("%d particles", (int)Particles::ParticleContext::GetNumParticles(this->previewObject));
    }
    ImGui::EndDisabled();
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleDocument::DrawEmitters()
{
    ImGui::SeparatorText("Emitters");
    if (ImGui::Button("Add"))
    {
        this->work.emitters.push_back(DefaultEmitter(Util::String::Sprintf("emitter %d", (int)this->work.emitters.size() + 1)));
        this->views.Append(CurveViews());
        this->selected = (IndexT)this->work.emitters.size() - 1;
        this->Changed();
    }
    const bool picked = this->selected >= 0 && this->selected < (IndexT)this->work.emitters.size();
    ImGui::SameLine();
    ImGui::BeginDisabled(!picked);
    if (ImGui::Button("Duplicate"))
    {
        this->OnEditAction(Editor::EditAction::Duplicate);
    }
    ImGui::SameLine();
    if (ImGui::Button("Delete"))
    {
        this->OnEditAction(Editor::EditAction::Delete);
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!picked || this->selected == 0);
    if (ImGui::ArrowButton("up", ImGuiDir_Up))
    {
        std::swap(this->work.emitters[this->selected], this->work.emitters[this->selected - 1]);
        std::swap(this->views[this->selected], this->views[this->selected - 1]);
        this->selected--;
        this->Changed();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!picked || this->selected + 1 >= (IndexT)this->work.emitters.size());
    if (ImGui::ArrowButton("down", ImGuiDir_Down))
    {
        std::swap(this->work.emitters[this->selected], this->work.emitters[this->selected + 1]);
        std::swap(this->views[this->selected], this->views[this->selected + 1]);
        this->selected++;
        this->Changed();
    }
    ImGui::EndDisabled();
    ImGui::EndDisabled();

    for (IndexT i = 0; i < (IndexT)this->work.emitters.size(); i++)
    {
        ToolkitUtil::ParticleEmitterWorkT& item = *this->work.emitters[i];
        ImGui::PushID(i);
        if (ImGui::Checkbox("##enabled", &item.enabled))
        {
            this->Changed();
        }
        ImGui::SetItemTooltip("A disabled emitter stays in the work file, but not in the effect");
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, item.solo ? ImGui::GetStyleColorVec4(ImGuiCol_PlotLinesHovered) : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        if (ImGui::SmallButton("S"))
        {
            item.solo = !item.solo;
            this->Changed();
        }
        ImGui::PopStyleColor();
        ImGui::SetItemTooltip("While emitters are solo only they play, in the level too, until none is solo");
        ImGui::SameLine();
        if (ImGui::Selectable(item.emitter->name.IsEmpty() ? "(unnamed)" : item.emitter->name.AsCharPtr(), this->selected == i))
        {
            this->selected = i;
        }
        ImGui::PopID();
    }
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleDocument::DrawEmitter(ToolkitUtil::ParticleEmitterWorkT& item, IndexT index)
{
    Render::ParticleEmitterT& e = *item.emitter;
    CurveViews& views = this->views[index];
    bool changed = false;
    ImGui::PushID(index);
    ImGui::PushItemWidth(-140.0f);

    if (ImGui::CollapsingHeader("Emitter", ImGuiTreeNodeFlags_DefaultOpen))
    {
        changed |= StringField("name", e.name);
        changed |= ParticleVec3Field("position", e.translation, 0.01f);
        ImGui::SetItemTooltip("Where the emitter sits in the effect");
        Ptr<ParticleDocument> self = this;
        Editor::AssetField("material", e.material.IsEmpty() ? IO::Path() : IO::Path::Parse(e.material), "mat", [self, index](const IO::Path& material)
        {
            if (self->IsClosed())
            {
                return;
            }
            self->pendingEmitter = index;
            self->pendingField = "material";
            self->pendingAsset = material;
            self->hasPendingAsset = true;
        });
        int maxParticles = (int)e.max_particles;
        if (ImGui::DragInt("max particles", &maxParticles, 1.0f, 0, 65535))
        {
            e.max_particles = (uint32_t)maxParticles;
            changed = true;
        }
        ImGui::SetItemTooltip("The most particles alive at once, 0 for as many as the spawn rate and lifetime give");
        changed |= StringField("notes", item.notes);
    }

    if (ImGui::CollapsingHeader("Timing", ImGuiTreeNodeFlags_DefaultOpen))
    {
        changed |= ImGui::DragFloat("duration", &e.duration, 0.01f, 0.001f, 1000.0f, "%.2f s", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::DragFloat("start delay", &e.start_delay, 0.01f, 0.0f, 1000.0f, "%.2f s", ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::Checkbox("looping", &e.looping);
        changed |= ImGui::DragFloat("prewarm", &e.prewarm, 0.01f, 0.0f, 60.0f, "%.2f s", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SetItemTooltip("Seconds run before the effect is first drawn, so it starts in full swing");
    }

    if (ImGui::CollapsingHeader("Spawn", ImGuiTreeNodeFlags_DefaultOpen))
    {
        changed |= ParticleCurveField("particles per second over the duration", e.spawn_rate, 0.0f, views.spawnRate);
        ImGui::TextUnformatted("bursts");
        for (size_t i = 0; i < e.bursts.size(); i++)
        {
            ImGui::PushID((int)i);
            Render::ParticleBurst& burst = e.bursts[i];
            float time = burst.time();
            int counts[2] = { (int)burst.count_min(), (int)burst.count_max() };
            ImGui::SetNextItemWidth(90.0f);
            bool edited = ImGui::DragFloat("##time", &time, 0.01f, 0.0f, 1000.0f, "at %.2f s", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(140.0f);
            edited |= ImGui::DragInt2("##count", counts, 1.0f, 0, 10000);
            if (edited)
            {
                burst = Render::ParticleBurst(time, (uint32_t)counts[0], (uint32_t)Math::max(counts[0], counts[1]));
                changed = true;
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("x"))
            {
                e.bursts.erase(e.bursts.begin() + i);
                changed = true;
                ImGui::PopID();
                break;
            }
            ImGui::PopID();
        }
        if (ImGui::SmallButton("add burst"))
        {
            e.bursts.push_back(Render::ParticleBurst(0.0f, 10, 10));
            changed = true;
        }
    }

    if (ImGui::CollapsingHeader("Shape", ImGuiTreeNodeFlags_DefaultOpen))
    {
        static const char* const Shapes[] = { "Point", "Sphere", "Box", "Cylinder", "Cone", "Mesh" };
        changed |= EnumField("shape", e.shape, Shapes, 6);
        switch (e.shape)
        {
            case Render::ParticleShape_Sphere:
                changed |= ImGui::DragFloat("radius", &e.shape_size.x, 0.01f, 0.0f, 1000.0f);
                break;
            case Render::ParticleShape_Box:
                changed |= ParticleVec3Field("size", e.shape_size, 0.01f);
                break;
            case Render::ParticleShape_Cylinder:
            case Render::ParticleShape_Cone:
                changed |= ImGui::DragFloat("radius", &e.shape_size.x, 0.01f, 0.0f, 1000.0f);
                changed |= ImGui::DragFloat("height", &e.shape_size.y, 0.01f, 0.0f, 1000.0f);
                break;
            case Render::ParticleShape_Mesh:
            {
                Ptr<ParticleDocument> self = this;
                Editor::AssetField("mesh", e.mesh.IsEmpty() ? IO::Path() : IO::Path::Parse(e.mesh), "msh", [self, index](const IO::Path& mesh)
                {
                    if (self->IsClosed())
                    {
                        return;
                    }
                    self->pendingEmitter = index;
                    self->pendingField = "mesh";
                    self->pendingAsset = mesh;
                    self->hasPendingAsset = true;
                });
                ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f), "Emitting from a mesh is not supported yet, it emits from a point");
                break;
            }
            default:
                break;
        }
        if (e.shape != Render::ParticleShape_Point && e.shape != Render::ParticleShape_Mesh)
        {
            changed |= ImGui::Checkbox("surface only", &e.surface_only);
        }
    }

    if (ImGui::CollapsingHeader("Start", ImGuiTreeNodeFlags_DefaultOpen))
    {
        changed |= ParticleRangeField("lifetime", e.lifetime, 0.01f, 0.001f, 1000.0f, "%.2f s");
        changed |= ImGui::Checkbox("uniform size", &e.uniform_size);
        changed |= ParticleSizeField("size", e.size, e.uniform_size);
        changed |= ParticleRangeField("rotation", e.rotation_start, 1.0f, -3600.0f, 3600.0f, "%.0f deg");
        changed |= ParticleRangeField("rotation rate", e.rotation_rate, 1.0f, -3600.0f, 3600.0f, "%.0f deg/s");
        changed |= ParticleRangeField("mass", e.mass, 0.01f, 0.001f, 1000.0f);
        changed |= ParticleColorField("color", e.color);
    }

    if (ImGui::CollapsingHeader("Velocity", ImGuiTreeNodeFlags_DefaultOpen))
    {
        static const char* const Modes[] = { "Along the shape's normal", "In a cone", "Between two vectors" };
        changed |= EnumField("direction", e.velocity_mode, Modes, 3);
        switch (e.velocity_mode)
        {
            case Render::ParticleVelocityMode_Normal:
                changed |= ParticleRangeField("speed", e.speed, 0.01f, 0.0f, 1000.0f, "%.2f m/s");
                changed |= ParticleRangeField("spread", e.spread, 0.5f, 0.0f, 180.0f, "%.0f deg");
                break;
            case Render::ParticleVelocityMode_Cone:
                changed |= ParticleRangeField("speed", e.speed, 0.01f, 0.0f, 1000.0f, "%.2f m/s");
                changed |= ParticleVec3Field("axis", e.velocity_axis, 0.01f);
                changed |= ImGui::DragFloat("cone angle", &e.cone_angle, 0.5f, 0.0f, 180.0f, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
                break;
            case Render::ParticleVelocityMode_Vector:
                changed |= ParticleVec3Field("from", e.velocity_min, 0.01f);
                changed |= ParticleVec3Field("to", e.velocity_max, 0.01f);
                break;
            default:
                break;
        }
        changed |= ImGui::DragFloat("inherit velocity", &e.inherit_velocity, 0.01f, 0.0f, 10.0f);
        changed |= ImGui::DragFloat("velocity from shape", &e.shape_velocity, 0.01f, -10.0f, 10.0f, "%.2f /s");
        ImGui::SetItemTooltip("Added to the start velocity: the spawn point's offset from the shape's center times this");
        ImGui::SetItemTooltip("How much of the emitter's own movement particles take with them");
    }

    if (ImGui::CollapsingHeader("Forces"))
    {
        changed |= ParticleVec3Field("gravity", e.gravity, 0.01f);
        changed |= ImGui::DragFloat("drag", &e.drag, 0.01f, 0.0f, 100.0f);
        ImGui::SetItemTooltip("How fast particles take on the wind's velocity, per second");
        changed |= ParticleVec3Field("wind", e.wind, 0.01f);
        changed |= ImGui::DragFloat("noise", &e.noise_strength, 0.01f, 0.0f, 1000.0f);
        changed |= ImGui::DragFloat("noise frequency", &e.noise_frequency, 0.01f, 0.0f, 100.0f);
        changed |= ImGui::DragFloat("vortex", &e.vortex_strength, 0.01f, -1000.0f, 1000.0f);
        changed |= ParticleVec3Field("vortex axis", e.vortex_axis, 0.01f);
        changed |= ImGui::DragFloat("attractor", &e.attractor_strength, 0.01f, -1000.0f, 1000.0f);
        changed |= ParticleVec3Field("attractor position", e.attractor, 0.01f);
    }

    if (ImGui::CollapsingHeader("Over life"))
    {
        changed |= ParticleColorCurvesField("color", e.red_over_life, e.green_over_life, e.blue_over_life, e.alpha_over_life, views.color);
        changed |= ParticleCurveField("width", e.size_x_over_life, 1.0f, views.sizeX);
        changed |= ParticleCurveField("height, the width's without keys", e.size_y_over_life, 1.0f, views.sizeY);
        changed |= ParticleCurveField("speed", e.velocity_over_life, 1.0f, views.velocity);
        changed |= ParticleCurveField("rotation rate", e.rotation_rate_over_life, 1.0f, views.rotationRate);
        changed |= ParticleVec2Field("size by speed", e.size_by_speed, 0.01f);
        ImGui::SetItemTooltip("Grows the width and height per meter per second of speed");
        changed |= ParticleVec2Field("size by speed max", e.size_by_speed_max, 0.01f);
    }

    if (ImGui::CollapsingHeader("Rendering"))
    {
        static const char* const Facings[] = { "Camera", "Along the velocity", "Around an axis", "Flat in the emitter's xz plane" };
        changed |= EnumField("facing", e.facing, Facings, 4);
        if (e.facing == Render::ParticleFacing_Axis)
        {
            changed |= ParticleVec3Field("facing axis", e.facing_axis, 0.01f);
        }
        if (e.facing == Render::ParticleFacing_Velocity)
        {
            changed |= ImGui::DragFloat("stretch", &e.stretch, 0.001f, 0.0f, 10.0f, "%.3f s");
            ImGui::SetItemTooltip("Seconds of movement the sprite is stretched over");
        }
        changed |= ImGui::Checkbox("fade seen from the side", &e.view_angle_fade);
        changed |= ImGui::DragFloat("depth fade", &e.depth_fade, 0.01f, 0.0f, 10.0f, "%.2f m");
        ImGui::SetItemTooltip("Meters in front of what is behind over which a sprite fades in, 0 doesn't fade");
        changed |= ParticleRangeField("alpha power", e.alpha_power, 0.01f, 0.0f, 16.0f);
        ImGui::SetItemTooltip("Each particle raises the texture's alpha to a power in this range, 0 to 0 leaves it");
        changed |= ImGui::Checkbox("lit color is an albedo", &e.lit_albedo);
        ImGui::SetItemTooltip("For lit materials: color times texture is kept within 0 to 1, and the material's emissive is not added");
        changed |= ImGui::Checkbox("render oldest first", &e.render_oldest_first);
        int grid[2] = { (int)e.subuv_columns, (int)e.subuv_rows };
        if (ImGui::DragInt2("sprite sheet", grid, 0.1f, 1, 64))
        {
            e.subuv_columns = (uint32_t)Math::max(grid[0], 1);
            e.subuv_rows = (uint32_t)Math::max(grid[1], 1);
            changed = true;
        }
        ImGui::SetItemTooltip("Columns and rows of frames in the texture");
        if (e.subuv_columns * e.subuv_rows > 1)
        {
            static const char* const Modes[] = { "A random frame", "Over life", "Frames per second" };
            changed |= EnumField("frame", e.subuv_mode, Modes, 3);
            if (e.subuv_mode == Render::ParticleSubUVMode_OverLife)
            {
                changed |= ParticleCurveField("frame over life, 0..1 over all frames", e.subuv_frame_over_life, 0.0f, views.frame);
            }
            else if (e.subuv_mode == Render::ParticleSubUVMode_FramesPerSecond)
            {
                changed |= ImGui::DragFloat("frames per second", &e.subuv_fps, 0.1f, 0.0f, 240.0f);
            }
            if (e.subuv_mode != Render::ParticleSubUVMode_Random)
            {
                changed |= ImGui::Checkbox("blend frames", &e.subuv_blend);
                ImGui::SetItemTooltip("Cross fade from each frame to the next instead of switching");
            }
        }
    }

    ImGui::PopItemWidth();
    ImGui::PopID();
    if (changed)
    {
        this->Changed();
    }
}

//------------------------------------------------------------------------------
/**
    The picked emitter's shape, as lines in the emitter's place in the effect. The preview plays
    the effect where it was made, so the emitter's place is where it is in the world.
*/
void
ParticleDocument::DrawShape(ImDrawList* drawList, const Math::mat4& viewProjection, const ImVec2& min, const ImVec2& max)
{
    if (this->selected < 0 || this->selected >= (IndexT)this->work.emitters.size())
    {
        return;
    }
    const Render::ParticleEmitterT& e = *this->work.emitters[this->selected]->emitter;
    const Math::mat4 transform = Math::trs(e.translation, e.rotation, Math::vec3(1.0f));
    const ImU32 color = IM_COL32(255, 200, 60, 200);

    auto project = [&](const Math::vec3& local, ImVec2& out)
    {
        const Math::vec4 clip = viewProjection * (transform * Math::vec4(local, 1.0f));
        if (clip.w <= 0.0001f)
        {
            return false;
        }
        const float x = clip.x / clip.w;
        const float y = clip.y / clip.w;
        out = ImVec2(min.x + (x * 0.5f + 0.5f) * (max.x - min.x), min.y + (0.5f - y * 0.5f) * (max.y - min.y));
        return true;
    };
    auto line = [&](const Math::vec3& a, const Math::vec3& b)
    {
        ImVec2 pa, pb;
        if (project(a, pa) && project(b, pb))
        {
            drawList->AddLine(pa, pb, color, 1.5f);
        }
    };
    // a circle around an axis, the axis 0 x, 1 y, 2 z
    auto circle = [&](const Math::vec3& center, float radius, int axis)
    {
        static const int NumSegments = 32;
        Math::vec3 previous;
        for (int i = 0; i <= NumSegments; i++)
        {
            const float a = N_PI_DOUBLE * float(i) / float(NumSegments);
            const float c = Math::cos(a) * radius;
            const float s = Math::sin(a) * radius;
            const Math::vec3 offset = axis == 0 ? Math::vec3(0.0f, c, s) : axis == 1 ? Math::vec3(c, 0.0f, s) : Math::vec3(c, s, 0.0f);
            const Math::vec3 point = center + offset;
            if (i > 0)
            {
                line(previous, point);
            }
            previous = point;
        }
    };

    const Math::vec3 size = e.shape_size;
    switch (e.shape)
    {
        case Render::ParticleShape_Sphere:
            circle(Math::vec3(0.0f), size.x, 0);
            circle(Math::vec3(0.0f), size.x, 1);
            circle(Math::vec3(0.0f), size.x, 2);
            break;
        case Render::ParticleShape_Box:
        {
            const Math::vec3 h = size * 0.5f;
            for (int i = 0; i < 4; i++)
            {
                const float sx = (i & 1) ? h.x : -h.x;
                const float sz = (i & 2) ? h.z : -h.z;
                line(Math::vec3(sx, -h.y, sz), Math::vec3(sx, h.y, sz));
            }
            for (float y : { -h.y, h.y })
            {
                line(Math::vec3(-h.x, y, -h.z), Math::vec3(h.x, y, -h.z));
                line(Math::vec3(h.x, y, -h.z), Math::vec3(h.x, y, h.z));
                line(Math::vec3(h.x, y, h.z), Math::vec3(-h.x, y, h.z));
                line(Math::vec3(-h.x, y, h.z), Math::vec3(-h.x, y, -h.z));
            }
            break;
        }
        case Render::ParticleShape_Cylinder:
            circle(Math::vec3(0.0f, -size.y * 0.5f, 0.0f), size.x, 1);
            circle(Math::vec3(0.0f, size.y * 0.5f, 0.0f), size.x, 1);
            line(Math::vec3(size.x, -size.y * 0.5f, 0.0f), Math::vec3(size.x, size.y * 0.5f, 0.0f));
            line(Math::vec3(-size.x, -size.y * 0.5f, 0.0f), Math::vec3(-size.x, size.y * 0.5f, 0.0f));
            break;
        case Render::ParticleShape_Cone:
            circle(Math::vec3(0.0f, size.y, 0.0f), size.x, 1);
            line(Math::vec3(0.0f), Math::vec3(size.x, size.y, 0.0f));
            line(Math::vec3(0.0f), Math::vec3(-size.x, size.y, 0.0f));
            line(Math::vec3(0.0f), Math::vec3(0.0f, size.y, size.x));
            line(Math::vec3(0.0f), Math::vec3(0.0f, size.y, -size.x));
            break;
        default:
            line(Math::vec3(-0.1f, 0.0f, 0.0f), Math::vec3(0.1f, 0.0f, 0.0f));
            line(Math::vec3(0.0f, -0.1f, 0.0f), Math::vec3(0.0f, 0.1f, 0.0f));
            line(Math::vec3(0.0f, 0.0f, -0.1f), Math::vec3(0.0f, 0.0f, 0.1f));
            break;
    }

    // the cone velocity's axis
    if (e.velocity_mode == Render::ParticleVelocityMode_Cone)
    {
        Math::vec3 axis = e.velocity_axis;
        if (Math::length(axis) > N_TINY)
        {
            line(Math::vec3(0.0f), Math::normalize(axis) * 0.5f);
        }
    }
}

//------------------------------------------------------------------------------
/**
*/
bool
ParticleDocument::OnSave(Util::String& outError)
{
    if (this->uncommitted)
    {
        this->Commit();
    }
    return WriteWorkFile(this->asset.WorkURI("assets"), this->work, outError);
}

//------------------------------------------------------------------------------
/**
    The commands undid themselves to the last save, which is what the work file has, so it is read
    again and shown, in case something was shown that never became a command
*/
void
ParticleDocument::OnRevert()
{
    Util::String error;
    if (this->ReadWorkFile(error))
    {
        this->uncommitted = false;
        this->ShowEffect();
    }
}

} // namespace GraphicsFeature
#endif // WITH_NEBULA_EDITOR
