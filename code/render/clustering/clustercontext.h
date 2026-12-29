#pragma once
//------------------------------------------------------------------------------
/**
    Context handling GPU cluster culling

    @copyright
    (C) 2019-2020 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "graphics/graphicscontext.h"
#include "graphics/view.h"
#include "coregraphics/buffer.h"
#include "coregraphics/window.h"
#include <array>

namespace Clustering
{

class ClusterContext : public Graphics::GraphicsContext
{
    __DeclarePluginContext();
public:
    /// constructor
    ClusterContext();
    /// destructor
    virtual ~ClusterContext();

    /// setup light context using CameraSettings
    static void Create(float ZNear, float ZFar, const CoreGraphics::WindowId window);

    /// get number of clusters 
    static const SizeT GetNumClusters();
    /// get cluster dimensions
    static const std::array<SizeT, 3> GetClusterDimensions();

    /// make the clusters for a view other than the one that runs the default frame script, or for that one if invalid
    static void SetView(const Graphics::ViewId view);

    /// update constants
    static void UpdateResources(const Graphics::FrameContext& ctx);
#ifndef PUBLIC_BUILD
    /// implement me
    static void OnRenderDebug(uint32_t flags);
#endif

    /// Update when framescript resizes
    static void Resize(const uint framescriptHash, SizeT width, SizeT height);

    /// Get cluster AABB buffer
    static const CoreGraphics::BufferId* GetClusterBuffer();
private:

    /// run light classification compute
    static void UpdateClusters();
};
} // namespace Clustering
