#pragma once
//------------------------------------------------------------------------------
/**
    @class GraphicsFeature::ParticleDocument

    A particle effect open in the asset editor: its emitters, each with what it emits from, what
    its particles start with, the forces on them and how they change over their life.

    The document edits the work file's emitters. Every change is shown at once, on the effect the
    scene uses, so the preview and every instance in the level play it, and becomes a command in
    the document's undo history once nothing is being dragged. While emitters are solo only they
    are played, in the level as well, which saving does not keep out of the effect.

    The preview plays the effect at the work file's preview speed, can be held and started over,
    and draws the shape the picked emitter emits from.

    @see
    Editor::AssetDocument

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#if WITH_NEBULA_EDITOR
#include "editorassets/assetdocument.h"
#include "graphicsfeature/editor/assets/assetpreview.h"
#include "graphicsfeature/editor/assets/particlewidgets.h"
#include "graphics/graphicsentity.h"
#include "resources/resourceid.h"
#include "util/array.h"
#include "util/blob.h"
#include "flat/particle.h"
#include "imgui.h"

namespace GraphicsFeature
{

class ParticleDocument final : public Editor::AssetDocument
{
    __DeclareClass(ParticleDocument)
public:
    ParticleDocument();
    virtual ~ParticleDocument();

    /// the preview, the emitters and the picked emitter's settings
    void Draw() override;
    /// the effect is in the preview while the tab is in front
    void OnShown(bool shown) override;
    /// duplicate or delete the picked emitter
    bool OnEditAction(Editor::EditAction action) override;
    /// an effect is written back
    bool CanSave() const override;

    /// open a particle effect in the asset editor. The type registry calls this for 'par'
    static void OpenAsset(const IO::Path& asset);
    /// write the work file of a new effect, one emitter spraying up out of a point
    static bool CreateAsset(const IO::Path& asset, const IO::URI& workFile, const Util::String& variant, Util::String& outError);

    /// set the emitters to the ones in a serialized work file. The commands change the effect through this
    void ApplyWork(const Util::Blob& work);

protected:
    bool OnOpen() override;
    void OnClose() override;
    bool OnSave(Util::String& outError) override;
    void OnRevert() override;

private:
    /// the curve fields of an emitter
    struct CurveViews
    {
        ParticleCurveView spawnRate;
        ParticleCurveView color[4];
        ParticleCurveView sizeX;
        ParticleCurveView sizeY;
        ParticleCurveView velocity;
        ParticleCurveView rotationRate;
        ParticleCurveView frame;
    };

    /// the effect finished loading
    void Loaded(Resources::ResourceId id);
    /// read the work file into the emitters. Returns false and says why when it can't be read
    bool ReadWorkFile(Util::String& outError);
    /// show the emitters as they are edited on the loaded effect
    void ShowEffect();
    /// something was changed, it is shown now and made a command once nothing is dragged
    void Changed();
    /// make what changed since the last command a command
    void Commit();
    /// take an asset a field picked, now that the frame that drew the field is over
    void RunPendingAsset();

    /// the preview's buttons
    void DrawToolbar();
    /// the list of emitters
    void DrawEmitters();
    /// the settings of an emitter
    void DrawEmitter(ToolkitUtil::ParticleEmitterWorkT& item, IndexT index);
    /// the shape of the picked emitter over the preview
    void DrawShape(ImDrawList* drawList, const Math::mat4& viewProjection, const ImVec2& min, const ImVec2& max);

    ToolkitUtil::ParticleWorkT work;
    /// the work as the last command left it, what a change is undone to
    Util::Blob committed;
    Resources::ResourceId resource;
    Graphics::GraphicsEntityId previewObject;
    AssetPreviewCamera previewCamera;
    Util::Array<CurveViews> views;
    IndexT selected;
    bool shown;
    bool paused;
    bool uncommitted;

    /// an asset a field picked, taken when the document draws next
    IndexT pendingEmitter;
    Util::String pendingField;
    IO::Path pendingAsset;
    bool hasPendingAsset;
};

} // namespace GraphicsFeature
#endif // WITH_NEBULA_EDITOR
