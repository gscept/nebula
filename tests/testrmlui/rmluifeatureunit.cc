//------------------------------------------------------------------------------
//  rmluifeatureunit.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "render/stdneb.h"
#include "rmluifeatureunit.h"
#include "rmlui/rmluicontext.h"
#include "graphics/graphicsserver.h"
#include "coregraphics/window.h"
#include "coregraphics/swapchain.h"
#include "frame/default.h"

#include <RmlUi/Core.h>

namespace Tests
{

__ImplementClass(Tests::RmlUiFeatureUnit, 'RMFU', Game::FeatureUnit);

namespace
{

/// counts clicks on the test button
class ClickListener : public Rml::EventListener
{
public:
    void ProcessEvent(Rml::Event& event) override
    {
        this->count++;
        Rml::Element* label = event.GetTargetElement()->GetOwnerDocument()->GetElementById("count");
        if (label != nullptr)
        {
            label->SetInnerRML(Rml::CreateString("clicked %d times", this->count));
        }
    }
    int count = 0;
};
ClickListener clickListener;

} // namespace

//------------------------------------------------------------------------------
/**
*/
RmlUiFeatureUnit::RmlUiFeatureUnit()
{
}

//------------------------------------------------------------------------------
/**
*/
RmlUiFeatureUnit::~RmlUiFeatureUnit()
{
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiFeatureUnit::OnActivate()
{
    FeatureUnit::OnActivate();

    RmlUi::RmlUiContext::LoadFontFace("proj:tests/testrmlui/data/LatoLatin-Regular.ttf");
    RmlUi::RmlUiContext::LoadFontFace("proj:tests/testrmlui/data/LatoLatin-Bold.ttf");
    this->document = RmlUi::RmlUiContext::LoadDocument("proj:tests/testrmlui/data/hello.rml");
    if (this->document != nullptr)
    {
        if (Rml::Element* button = this->document->GetElementById("clicker"))
        {
            button->AddEventListener(Rml::EventId::Click, &clickListener);
        }
        this->document->Show();
    }

    // nothing else presents the frame when running without the editor
    Graphics::GraphicsServer::Instance()->AddEndFrameCall([](IndexT frameIndex, IndexT bufferIndex)
    {
        CoreGraphics::SwapchainId swapchain = CoreGraphics::WindowGetSwapchain(CoreGraphics::MainWindow);
        CoreGraphics::SwapchainSwap(swapchain);
        CoreGraphics::QueueType queue = CoreGraphics::SwapchainGetQueueType(swapchain);

        CoreGraphics::CmdBufferId cmdBuf = CoreGraphics::SwapchainAllocateCmds(swapchain);
        CoreGraphics::CmdBufferBeginInfo beginInfo;
        beginInfo.submitDuringPass = false;
        beginInfo.resubmittable = false;
        beginInfo.submitOnce = true;
        CoreGraphics::CmdBeginRecord(cmdBuf, beginInfo);
        CoreGraphics::CmdBeginMarker(cmdBuf, NEBULA_MARKER_TURQOISE, "Swap");

        FrameScript_default::Synchronize("Present_Sync", cmdBuf, CoreGraphics::GraphicsQueueType, { { (FrameScript_default::TextureIndex)FrameScript_default::Export_ColorBuffer.index, CoreGraphics::PipelineStage::TransferRead } }, nullptr);
        CoreGraphics::SwapchainCopy(swapchain, cmdBuf, FrameScript_default::Export_ColorBuffer.tex);

        CoreGraphics::CmdEndMarker(cmdBuf);
        CoreGraphics::CmdFinishQueries(cmdBuf);
        CoreGraphics::CmdEndRecord(cmdBuf);
        CoreGraphics::SubmitCommandBuffers(
            { cmdBuf }
            , queue
            , { FrameScript_default::Submission_Scene }
#if NEBULA_GRAPHICS_DEBUG
            , "Swap"
#endif
        );
        CoreGraphics::DeferredDestroyCmdBuffer(cmdBuf);
    });
}

//------------------------------------------------------------------------------
/**
*/
void
RmlUiFeatureUnit::OnDeactivate()
{
    RmlUi::RmlUiContext::CloseDocument(this->document);
    this->document = nullptr;
    FeatureUnit::OnDeactivate();
}

} // namespace Tests
