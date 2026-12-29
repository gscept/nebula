#pragma once
//------------------------------------------------------------------------------
/**
	@class Graphics::GlobalConstants

	Management place for global constants, such as those in the tick/frame groups

	@copyright
	(C) 2022 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "gpulang/render/system_shaders/shared.h"
#include "coregraphics/config.h"
namespace Graphics
{

struct GlobalConstantsCreateInfo
{

};

enum class GlobalTables
{
    GraphicsQueue,
    ComputeQueue,

    NumQueues
};
/// Create global constants
void CreateGlobalConstants(const GlobalConstantsCreateInfo& info);
/// Destroy global constants
void DestroyGlobalConstants();

/// Run when starting frame
void AllocateGlobalConstants();
/// Apply bindless texture writes queued during this frame to its tick tables, call before submitting the frame
void CommitPendingTickTables(uint32_t bufferIndex);

/// Set tick params
void UpdateTickParams(const Shared::PerTickParams::STRUCT& tickParams);
/// Set view params
void UpdateViewConstants(const Shared::ViewConstants::STRUCT& viewConstants);
/// Set camera params
void UpdateShadowConstants(const Shared::ShadowViewConstants::STRUCT& shadowViewConstants);
/// Flush constants by recording update command to command buffer
void FlushUpdates(const CoreGraphics::CmdBufferId buf, const CoreGraphics::QueueType queue);

/// Get frame constant offsets
void GetOffsets(uint64_t& tickOffset, uint64_t& viewOffset, uint64_t& shadowOffset, const GlobalTables table);

/// Get tick params constant buffer
const Shared::PerTickParams::STRUCT& GetTickParams();

/// Set the depth that is behind the pixels of the view being drawn, particles fade against it. Invalid is the depth of the game's view
void SetSceneDepthTexture(const CoreGraphics::TextureId depth);
/// Set global irradiance and cubemaps
void SetGlobalEnvironmentTextures(const CoreGraphics::TextureId& env, const CoreGraphics::TextureId& irr, const SizeT numMips);
/// Setup gbuffer bindings
void SetupBufferConstants();

/// Get per-tick resource table for queue
const CoreGraphics::ResourceTableId GetFrameResourceTable(uint32_t bufferIndex, GlobalTables table);
/// Get per-tick resource tables for all queues
const std::array<CoreGraphics::ResourceTableId, (uint)GlobalTables::NumQueues> GetFrameResourceTables(uint32_t bufferIndex);

/// Get per-tick resource table for queue
const CoreGraphics::ResourceTableId GetTickResourceTable(uint32_t bufferIndex, GlobalTables table);
/// Get per-tick resource table for all queues
const std::array<CoreGraphics::ResourceTableId, (uint)GlobalTables::NumQueues> GetTickResourceTables(uint32_t bufferIndex);

/// Storage buffers in the graphics frame table that are written on the CPU every frame
enum class FrameStorageBuffer
{
    Objects,
    ObjectInstances,

    NumBuffers
};
/// Get memory for this frame's contents of the buffer. Call once a frame, before anything that uses the frame table is recorded
byte* FrameStorageBufferMap(FrameStorageBuffer buffer, size_t byteSize);
/// Make what was written to this frame's buffer visible to the GPU
void FrameStorageBufferFlush(FrameStorageBuffer buffer);

/// Get the different per-queue resource tables
const std::array<CoreGraphics::QueueType, (uint)GlobalTables::NumQueues> GetTableQueues();
}
