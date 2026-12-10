#pragma once
//------------------------------------------------------------------------------
/**
    @class Curves::CurveLoader

    Reads curve files: the curve is taken from the file's bytes and baked into its samples before
    the resource is said to be loaded.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "resources/resourceloader.h"

namespace Curves
{

class CurveLoader : public Resources::ResourceLoader
{
    __DeclareClass(CurveLoader);

public:
    /// make the curve the file holds and put it in the pool
    ResourceInitOutput InitializeResource(const ResourceLoadJob& job, const Ptr<IO::Stream>& stream) override;
    /// the file was loaded again while its curve was in use, so the curve in the pool is filled with
    /// what the new file holds
    ResourceInitOutput ReinitializeResource(const ResourceLoadJob& job, const Ptr<IO::Stream>& stream) override;

private:
    /// let go of the curve the resource held
    void Unload(const Resources::ResourceId id) override;
};

} // namespace Curves
