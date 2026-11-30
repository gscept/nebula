#pragma once
//------------------------------------------------------------------------------
/**
    Tests::RmlUiFeatureUnit

    Loads a test document into the RmlUi context, binds a game component to a
    data model and presents the frame.

    Run with -selftest to drive input through the RmlUi input path and check the
    data binding in both directions. The app prints PASS/FAIL per check and quits.

    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "game/featureunit.h"
#include "game/entity.h"
#include "util/string.h"

namespace Rml
{
class ElementDocument;
}

namespace RmlUi
{
struct ComponentBinding;
}

namespace Tests
{

class RmlUiFeatureUnit : public Game::FeatureUnit
{
    __DeclareClass(RmlUiFeatureUnit)
public:
    /// constructor
    RmlUiFeatureUnit();
    /// destructor
    ~RmlUiFeatureUnit();

    /// called when the feature is attached
    void OnAttach() override;
    /// called when the feature is activated
    void OnActivate() override;
    /// called when the feature is deactivated
    void OnDeactivate() override;
    /// called at the beginning of each frame
    void OnBeginFrame() override;

private:
    /// report a check
    void Check(bool passed, const char* what);

    Rml::ElementDocument* document = nullptr;
    Game::Entity player;
    RmlUi::ComponentBinding* binding = nullptr;
    bool selfTest = false;
    int frame = 0;
    int failures = 0;
};

} // namespace Tests
