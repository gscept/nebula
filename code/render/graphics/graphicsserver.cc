//------------------------------------------------------------------------------
// graphicsserver.cc
// (C)2017-2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------

#include "graphicsserver.h"
#include "graphicscontext.h"
#include "view.h"
#include "resources/resourceserver.h"

#include "coregraphics/textureloader.h"
#include "coregraphics/meshloader.h"
#include "coregraphics/gpulangshaderloader.h"
#include "coreanimation/animationloader.h"
#include "characters/skeletonloader.h"
#include "particles/particleloader.h"
#include "models/modelloader.h"
#include "materials/materialloader.h"

#include "renderutil/drawfullscreenquad.h"
#include "renderutil/geometryhelpers.h"
#include "io/ioserver.h"

#include "bindlessregistry.h"
#include "globalconstants.h"

#include "frame/default.h"
#include "frame/shadows.h"

#include "app/application.h"
#include "coregraphics/swapchain.h"

namespace Graphics
{

__ImplementClass(Graphics::GraphicsServer, 'GFXS', Core::RefCounted);
__ImplementSingleton(Graphics::GraphicsServer);

//------------------------------------------------------------------------------
/**
*/
GraphicsServer::GraphicsServer()
    : resizeCall(nullptr)
    , maxWindowWidth(0)
    , maxWindowHeight(0)
    , isOpen(false)

{
    __ConstructSingleton;
}

//------------------------------------------------------------------------------
/**
*/
GraphicsServer::~GraphicsServer()
{
    __DestructSingleton;
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsServer::Open()
{
    n_assert(!this->isOpen);

    if (FrameSync::FrameSyncTimer::HasInstance())
    {
        this->timer = FrameSync::FrameSyncTimer::Instance();
        this->ownsTimer = false;
    }
    else
    {
        this->timer = FrameSync::FrameSyncTimer::Create();
        this->ownsTimer = true;
    }
    this->isOpen = true;

    this->displayDevice = CoreGraphics::DisplayDevice::Create();
    this->displayDevice->Open();

    const Util::CommandLineArgs& args = App::Application::Instance()->GetCmdLineArgs();

    CoreGraphics::GraphicsDeviceCreateInfo gfxInfo {
        .globalConstantBufferMemorySize = 16_MB,
        .globalVertexBufferMemorySize = 1024_MB,
        .globalIndexBufferMemorySize = 512_MB,
        .globalUploadMemorySize = 100_MB,
        .memoryHeaps = {
            64_MB,                  // Device local memory block size
            32_MB,                  // Host coherent memory block size
            64_MB,                  // Host cached memory block size
            8_MB,                   // Device <-> host mirrored memory block size
        },
        .maxOcclusionQueries = 0x100000,
        .maxTimestampQueries = 0x40000,
        .maxStatisticsQueries = 0x100,
        .numBufferedFrames = 3,
        .enableValidation = args.GetBoolFlag("-gfxvalidation"),
        .features = {
            .enableRayTracing = args.GetBoolFlag("-enableraytracing"),
            .enableMeshShaders = !args.GetBoolFlag("-disablemeshshaders"),
            .enableVariableRateShading = !args.GetBoolFlag("-disablevariablerateshading"),
#if NEBULA_GRAPHICS_DEBUG
            .enableGPUCrashAnalytics = !args.GetBoolFlag("-disablegpucrashanalytics")
#endif
        }
    };
    this->graphicsDevice = CoreGraphics::CreateGraphicsDevice(gfxInfo);

    if (this->graphicsDevice)
    {
        this->shaderLoader = CoreGraphics::GPULangShaderLoader::Create(); this->shaderLoader->Setup();

        // Setup shader server
        Resources::ResourceServer::Instance()->RegisterStreamLoader("gplb", this->shaderLoader);
        this->shaderServer = CoreGraphics::ShaderServer::Create();
        this->shaderServer->Open();

        // Setup bindless registry and global constants hub
        BindlessRegistryCreateInfo bindlessRegistryInfo;
        CreateBindlessRegistry(bindlessRegistryInfo);

        GlobalConstantsCreateInfo globalConstantsInfo;
        CreateGlobalConstants(globalConstantsInfo);

        this->modelLoader = Models::ModelLoader::Create(); this->modelLoader->Setup();
        this->meshLoader = CoreGraphics::MeshLoader::Create();  this->meshLoader->Setup();
        this->textureLoader = CoreGraphics::TextureLoader::Create(); this->textureLoader->Setup();
        this->materialLoader = Materials::MaterialLoader::Create(); this->materialLoader->Setup();
        this->animationLoader = CoreAnimation::AnimationLoader::Create(); this->animationLoader->Setup();
        this->skeletonLoader = Characters::SkeletonLoader::Create(); this->skeletonLoader->Setup();
        this->particleLoader = Particles::ParticleLoader::Create(); this->particleLoader->Setup();


        // New loaders
        Resources::ResourceServer::Instance()->RegisterStreamLoader("mdl", this->modelLoader);
        Resources::ResourceServer::Instance()->RegisterStreamLoader("msh", this->meshLoader);
        Resources::ResourceServer::Instance()->RegisterStreamLoader("tex", this->textureLoader);
        Resources::ResourceServer::Instance()->RegisterStreamLoader("mat", this->materialLoader);

        // Register graphics resource loaders
        Resources::ResourceServer::Instance()->RegisterStreamLoader("dds", this->textureLoader);
        Resources::ResourceServer::Instance()->RegisterStreamLoader("nax", this->animationLoader);
        Resources::ResourceServer::Instance()->RegisterStreamLoader("nsk", this->skeletonLoader);
        Resources::ResourceServer::Instance()->RegisterStreamLoader("nvx", this->meshLoader);
        Resources::ResourceServer::Instance()->RegisterStreamLoader("sur", this->materialLoader);
        Resources::ResourceServer::Instance()->RegisterStreamLoader("n3", this->modelLoader);
        Resources::ResourceServer::Instance()->RegisterStreamLoader("par", this->particleLoader);

        // Add URN namespaces to resources (OS specific)
    #if defined __WIN32__ || __linux__ || __POSIX__
        IO::Path::AddExportMapping("mdl", "n3");
        IO::Path::AddExportMapping("msh", "nvx");
        IO::Path::AddExportMapping("tex", "dds");
        IO::Path::AddExportMapping("mat", "mat");
        IO::Path::AddExportMapping("par", "par");
        IO::Path::AddExportMapping("ske", "nsk");
        IO::Path::AddExportMapping("ani", "nax");
    #else
        #error "Platform unsupported"
    #endif

        RenderUtil::DrawFullScreenQuad::Setup();

        // load base textures before setting up major subsystems
        const unsigned int white[6] = {0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF};
        const unsigned int black[6] = {0x00000000, 0x0000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000};
        CoreGraphics::TextureCreateInfo texInfo;
        texInfo.usage = CoreGraphics::TextureUsage::Sample;

        texInfo.tag = "system";
        texInfo.format = CoreGraphics::PixelFormat::R8G8B8A8;
        texInfo.bindless = true;
        texInfo.dataSize = sizeof(white);

        texInfo.type = CoreGraphics::TextureType::Texture1D;
        texInfo.name = "White1D";
        texInfo.data = &white;
        CoreGraphics::White1D = CoreGraphics::CreateTexture(texInfo);

        texInfo.type = CoreGraphics::TextureType::Texture1DArray;
        texInfo.name = "White1DArray";
        texInfo.data = &white;
        CoreGraphics::White1DArray = CoreGraphics::CreateTexture(texInfo);

        texInfo.type = CoreGraphics::TextureType::Texture2D;
        texInfo.name = "White2D";
        texInfo.data = &white;
        CoreGraphics::White2D = CoreGraphics::CreateTexture(texInfo);

        texInfo.type = CoreGraphics::TextureType::Texture2D;
        texInfo.name = "Black2D";
        texInfo.data = &black;
        CoreGraphics::Black2D = CoreGraphics::CreateTexture(texInfo);

        texInfo.type = CoreGraphics::TextureType::Texture2DArray;
        texInfo.name = "White2DArray";
        texInfo.data = &white;
        CoreGraphics::White2DArray = CoreGraphics::CreateTexture(texInfo);

        texInfo.type = CoreGraphics::TextureType::Texture3D;
        texInfo.name = "White3D";
        texInfo.data = &white;
        CoreGraphics::White3D = CoreGraphics::CreateTexture(texInfo);

        texInfo.type = CoreGraphics::TextureType::TextureCube;
        texInfo.name = "WhiteCube";
        texInfo.layers = 6;
        texInfo.data = &white;
        CoreGraphics::WhiteCube = CoreGraphics::CreateTexture(texInfo);

        texInfo.type = CoreGraphics::TextureType::TextureCubeArray;
        texInfo.name = "WhiteCubeArray";
        texInfo.layers = 6;
        texInfo.data = &white;
        CoreGraphics::WhiteCubeArray = CoreGraphics::CreateTexture(texInfo);

        const unsigned int red = 0x000000FF;
        const unsigned int green = 0x0000FF00;
        const unsigned int blue = 0x00FF0000;
        texInfo.type = CoreGraphics::TextureType::Texture2D;

        texInfo.name = "Red2D";
        texInfo.data = &red;
        texInfo.layers = 1;
        CoreGraphics::Red2D = CoreGraphics::CreateTexture(texInfo);

        texInfo.name = "Green2D";
        texInfo.data = &green;
        CoreGraphics::Green2D = CoreGraphics::CreateTexture(texInfo);

        texInfo.name = "Blue2D";
        texInfo.data = &blue;
        CoreGraphics::Blue2D = CoreGraphics::CreateTexture(texInfo);

        const unsigned int flatNormal = 0x00007F7F;
        texInfo.name = "FlatNormal2D";
        texInfo.data = &flatNormal;
        CoreGraphics::FlatNormal2D = CoreGraphics::CreateTexture(texInfo);

        const unsigned int defaultMaterial = 0xFFFFFF00;
        texInfo.name = "DefaultMaterial2D";
        texInfo.data = &defaultMaterial;
        CoreGraphics::DefaultMaterial2D = CoreGraphics::CreateTexture(texInfo);

        CoreGraphics::RectangleMesh = RenderUtil::GeometryHelpers::CreateRectangle();
        CoreGraphics::DiskMesh = RenderUtil::GeometryHelpers::CreateDisk(16);

        this->shapeRenderer = CoreGraphics::ShapeRenderer::Create();
        this->shapeRenderer->Open();

        this->textRenderer = CoreGraphics::TextRenderer::Create();
        this->textRenderer->Open();

        // start timer
        if (!this->timer->IsTimeRunning())
            this->timer->StartTime();

        // tell the resource manager to load default resources once we are done setting everything up
        Resources::ResourceServer::Instance()->LoadDefaultResources();
    }
    else
    {
        n_error("Failed to create render device");
    }
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsServer::Close()
{
    n_assert(this->isOpen);

    this->isOpen = false;

    // Make sure to flush the graphics commands before shutting down
    RenderUtil::DrawFullScreenQuad::Discard();

    this->textRenderer->Close();
    this->textRenderer = nullptr;

    this->shapeRenderer->Close();
    this->shapeRenderer = nullptr;

    this->shaderServer->Close();
    this->shaderServer = nullptr;

    this->displayDevice->Close();

    this->timer->StopTime();
    this->timer = nullptr;

    Resources::ResourceServer::Instance()->DeregisterStreamLoader("dds", this->textureLoader);
    Resources::ResourceServer::Instance()->DeregisterStreamLoader("nax", this->animationLoader);
    Resources::ResourceServer::Instance()->DeregisterStreamLoader("nsk", this->skeletonLoader);
    Resources::ResourceServer::Instance()->DeregisterStreamLoader("nvx", this->meshLoader);
    Resources::ResourceServer::Instance()->DeregisterStreamLoader("sur", this->materialLoader);
    Resources::ResourceServer::Instance()->DeregisterStreamLoader("n3", this->modelLoader);

    if (this->graphicsDevice)
    {
        CoreGraphics::DestroyGraphicsDevice();
    }

    // the last reference ends the connection to the window system, which the Vulkan instance and the last pending
    // swapchains still use while they are destroyed
    this->displayDevice = nullptr;
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsServer::RegisterGraphicsContext(GraphicsContextFunctionBundle* context, GraphicsContextState* state)
{
    // Make sure the context is made aware of all the views created thus far
    for (auto& view : this->views)
    {
        if (context->OnViewCreated)
        {
            context->OnViewCreated(view);
        }
    }
    this->contexts.Append(context);
    this->states.Append(state);
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsServer::UnregisterGraphicsContext(GraphicsContextFunctionBundle* context)
{
    IndexT i = this->contexts.FindIndex(context);
    n_assert(i != InvalidIndex);
    this->contexts.EraseIndex(i);
    this->states.EraseIndex(i);
}

//------------------------------------------------------------------------------
/**
*/
bool
GraphicsServer::OnWindowResized(CoreGraphics::WindowId wndId)
{
    bool ret = false;
    const CoreGraphics::DisplayMode mode = CoreGraphics::WindowGetDisplayMode(wndId);

    // Only resize if bigger
    if (this->maxWindowWidth < mode.GetWidth() || this->maxWindowHeight < mode.GetHeight())
    {
        this->maxWindowWidth = Math::max(mode.GetWidth(), this->maxWindowWidth);
        this->maxWindowHeight = Math::max(mode.GetHeight(), this->maxWindowHeight);

        // First, call the resize callback to trigger an update of the frame scripts
        if (this->resizeCall != nullptr)
            this->resizeCall(this->maxWindowWidth, this->maxWindowHeight);

        ret = true;
    }

    return ret;
}

//------------------------------------------------------------------------------
/**
*/
GraphicsEntityId
GraphicsServer::CreateGraphicsEntity()
{
    GraphicsEntityId id;
    this->entityPool.Allocate(id.id);
    return id;
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsServer::DiscardGraphicsEntity(const GraphicsEntityId id)
{
    this->entityPool.Deallocate(id.id);
}

//------------------------------------------------------------------------------
/**
*/
bool
GraphicsServer::IsValidGraphicsEntity(const GraphicsEntityId id)
{
    return this->entityPool.IsValid(id.id);
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsServer::AddWindow(const CoreGraphics::WindowId window)
{
    n_assert(this->windows.Find(window) == nullptr);
    this->windows.Append(window);

    // Don't resize if it's the main window
    if (window != CoreGraphics::MainWindow)
        this->OnWindowResized(window);
    else
    {
        CoreGraphics::DisplayMode mode = CoreGraphics::WindowGetDisplayMode(window);
        this->maxWindowWidth = mode.GetWidth();
        this->maxWindowHeight = mode.GetHeight();
    }
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsServer::RemoveWindow(const CoreGraphics::WindowId window)
{
    auto it = this->windows.Find(window);
    n_assert(it != nullptr);
    this->windows.Erase(it);
}

//------------------------------------------------------------------------------
/**
*/
const Util::Array<CoreGraphics::WindowId>&
GraphicsServer::GetWindows() const
{
    return this->windows;
}

//------------------------------------------------------------------------------
/**
*/
ViewId
GraphicsServer::CreateView(
    const Util::StringAtom& name
    , bool(*render)(const Math::rectangle<int>&, IndexT, IndexT)
    , const Math::rectangle<int>& viewport
    , Graphics::StageMask stageMask
    , std::function<void(IndexT, IndexT)> preViewCallback
    , std::function<void(IndexT, IndexT)> postViewCallback
)
{
    n_assert(viewport.width() > 0 && viewport.height() > 0);

    Graphics::ViewCreateInfo info;
    info.frameScript = render;
    info.viewport = viewport;
    info.stageMask = stageMask;
    ViewId view = Graphics::CreateView(info);

    this->views.Append(view);
    this->viewsByName.Add(name, view);
    this->preViewCallbacks.Append(preViewCallback);
    this->postViewCallbacks.Append(postViewCallback);

    // invoke all interested contexts
    IndexT i;
    for (i = 0; i < this->contexts.Size(); i++)
    {
        if (this->contexts[i]->OnViewCreated != nullptr)
            this->contexts[i]->OnViewCreated(view);
    }
    return view;
}

//------------------------------------------------------------------------------
/**
*/
ViewId
GraphicsServer::CreateView(const Util::StringAtom& name)
{
    Graphics::ViewCreateInfo info;
    ViewId view = Graphics::CreateView(info);

    this->views.Append(view);
    this->viewsByName.Add(name, view);

    // invoke all interested contexts
    IndexT i;
    for (i = 0; i < this->contexts.Size(); i++)
    {
        if (this->contexts[i]->OnViewCreated != nullptr)
            this->contexts[i]->OnViewCreated(view);
    }
    return view;
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsServer::DiscardView(const ViewId view)
{
    IndexT idx = this->views.FindIndex(view);
    n_assert(idx != InvalidIndex);
    this->views.EraseIndex(idx);
    // invoke all interested contexts
    for (IndexT i = 0; i < this->contexts.Size(); i++)
    {
        if (this->contexts[i]->OnDiscardView != nullptr)
            this->contexts[i]->OnDiscardView(view);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsServer::SetCurrentView(const ViewId view)
{
    this->currentView = view;
}

//------------------------------------------------------------------------------
/**
*/
const Graphics::ViewId
GraphicsServer::GetView(const Util::StringAtom& name)
{
    if (this->viewsByName.FindIndex(name) == InvalidIndex)
        return InvalidViewId;
    return this->viewsByName[name];
}

//------------------------------------------------------------------------------
/**
*/
const Graphics::ViewId
GraphicsServer::GetCurrentView() const
{
    return this->currentView;
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsServer::AddEndFrameCall(void(*func)(IndexT frameIndex, IndexT bufferIndex))
{
    this->endFrameCallbacks.Append(func);
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsServer::RenderDebug(uint32_t flags)
{
    IndexT i;
    for (i = 0; i < this->contexts.Size(); i++)
    {
        if (this->contexts[i]->OnRenderDebug != nullptr)
            this->contexts[i]->OnRenderDebug(flags);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsServer::RunPreLogic()
{
    N_SCOPE(PreLogic, Graphics);
    if (this->ownsTimer)
        this->timer->UpdateTimePolling();

    this->frameContext.frameIndex = this->timer->GetFrameIndex();
    this->frameContext.frameTime = this->timer->GetFrameTime();
    this->frameContext.time = this->timer->GetTime();
    this->frameContext.ticks = this->timer->GetTicks();
    this->frameContext.bufferIndex = CoreGraphics::GetBufferedFrameIndex();

    // Update pending texture views
    this->shaderServer->UpdateResources();

    // update shader server
    Graphics::AllocateGlobalConstants();
    this->shaderServer->BeforeFrame();

    // Collect garbage
    IndexT i;
    for (i = 0; i < this->contexts.Size(); i++)
    {
        auto state = this->states[i];
        state->CleanupDelayedRemoveQueue();

        // give contexts a chance to defragment their data
        if (state->Defragment != nullptr)
            state->Defragment();
    }

    N_MARKER_BEGIN(ContextPreLogic, Graphics);
    for (auto& call : this->preLogicCalls)
    {
        call(this->frameContext);
    }
    N_MARKER_END();

    // Go through views and call before view
    for (IndexT i = 0; i < this->views.Size(); i++)
    {
        const ViewId view = this->views[i];

        if (!ViewIsEnabled(view))
            continue;

        // begin frame on view, this will construct view build jobs
        this->currentView = view;
        N_MARKER_BEGIN(ContextPerView, Graphics);
        for (auto& call : this->preLogicViewCalls)
        {
            call(view, this->frameContext);
        }
        N_MARKER_END();
        this->currentView = InvalidViewId;
    }
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsServer::RunPostLogic()
{
    N_SCOPE(PostLogic, Graphics);

    N_MARKER_BEGIN(ContextPostLogic, Graphics);
    for (auto& call : this->postLogicCalls)
    {
        call(this->frameContext);
    }
    N_MARKER_END();
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsServer::Render()
{
    N_SCOPE(RenderViews, Graphics);
    IndexT i;

    // Go through views and call before view
    for (i = 0; i < this->views.Size(); i++)
    {
        const ViewId view = this->views[i];
            
        if (!ViewIsEnabled(view))
            continue;

        this->currentView = view;

        N_MARKER_BEGIN(ViewPreRender, Graphics)
        for (auto& call : this->postLogicViewCalls)
        {
            call(view, this->frameContext);
        }
        N_MARKER_END()
        ViewApply(view);

        N_MARKER_BEGIN(ViewPreFrameCallback, Graphics)
        auto& preViewCallback = this->preViewCallbacks[i];
        if (preViewCallback != nullptr)
            preViewCallback(this->frameContext.frameIndex, this->frameContext.bufferIndex);
        N_MARKER_END()

        if (ViewRender(view, this->frameContext.frameIndex, this->frameContext.time, this->frameContext.bufferIndex))
        {
            Math::rectangle<int> viewport = ViewGetViewport(view);

            // Frames before this one may still be running on the GPU, so the resize handlers must not
            // change anything those frames read. A descriptor rewritten under a running shader can be read
            // half old and half new, which has faulted and hung the GPU on resize. The handlers keep one
            // resource table per buffered frame, write this frame's table right away and the others when
            // their frames come around, see ResourceTableSet::Invalidate

            // First, call the resize callback to trigger an update of the frame scripts
            if (this->resizeCall != nullptr)
            {
                this->resizeCall(viewport.width(), viewport.height());
            }
            for (IndexT i = 0; i < this->contexts.Size(); ++i)
            {
                if (this->contexts[i]->OnViewportResized != nullptr)
                {
                    this->contexts[i]->OnViewportResized(FrameScript_default::ID, viewport.width(), viewport.height());
                }
            }

            CoreGraphics::InvalidateGraphicsPipelineCache();
        }
        this->currentView = InvalidViewId;

        N_MARKER_BEGIN(ViewPostFrameCallback, Graphics)
        auto& postViewCallback = this->postViewCallbacks[i];
        if (postViewCallback != nullptr)
            postViewCallback(this->frameContext.frameIndex, this->frameContext.bufferIndex);
        N_MARKER_END()
    }
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsServer::EndFrame()
{
    N_SCOPE(EndFrame, Graphics);

    Util::Array<CoreGraphics::SemaphoreId> renderSemaphores;

    for (auto& func : this->endFrameCallbacks)
    {
        func(this->frameContext.frameIndex, this->frameContext.bufferIndex);
    }

    // The waits for the acquired images are added where the images are copied to, see SwapchainCopy
    for (auto& wnd : this->windows)
    {
        CoreGraphics::SwapchainId swapchain = WindowGetSwapchain(wnd);
        renderSemaphores.Append(CoreGraphics::SwapchainGetCurrentRenderingSemaphore(swapchain));
    }

    // Make textures registered during this frame visible to it before anything is submitted
    Graphics::CommitPendingTickTables(this->frameContext.bufferIndex);

    // Finish submissions
    CoreGraphics::FinishFrame(this->frameContext.frameIndex, renderSemaphores);
}

//------------------------------------------------------------------------------
/**
*/
void
GraphicsServer::NewFrame()
{
    // Wait and get new frame
    CoreGraphics::NewFrame();

    // Consider this whole block of code viable for updating resource tables
    //CoreGraphics::ResourceTableBlock(false);
}

} // namespace Graphics
