#pragma once
//------------------------------------------------------------------------------
/**
    Tests::RmlUiFeatureUnit

    Loads a test document into the RmlUi context and presents the frame

    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "game/featureunit.h"

namespace Rml
{
class ElementDocument;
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

    /// called when the feature is activated
    void OnActivate() override;
    /// called when the feature is deactivated
    void OnDeactivate() override;

private:
    Rml::ElementDocument* document = nullptr;
};

} // namespace Tests
