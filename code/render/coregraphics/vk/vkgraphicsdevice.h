#pragma once
//------------------------------------------------------------------------------
/**
    The Vulkan implementation of the graphics device.

    All functions in the Vulkan namespace are internal helper functions specifically for Vulkan,
    the other functions implement the abstraction layer.

    @copyright
    (C) 2018-2020 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "coregraphics/graphicsdevice.h"
#include "vkbarrier.h"
#include "vksubcontexthandler.h"
#include "vkcommandbufferthread.h"
#include "vkmemory.h"


namespace Vulkan
{


/// setup graphics adapter
void SetupAdapter(CoreGraphics::GraphicsDeviceCreateInfo::Features features);

/// get vk instance
VkInstance GetInstance();
/// get the currently activated device
VkDevice GetCurrentDevice();
/// get the currently activated physical device
VkPhysicalDevice GetCurrentPhysicalDevice();
/// get the current device features
VkPhysicalDeviceFeatures GetCurrentFeatures();
/// get pipeline cache
VkPipelineCache GetPipelineCache();
/// get memory properties
VkPhysicalDeviceMemoryProperties GetMemoryProperties();
/// get main command buffer
VkCommandBuffer GetMainBuffer(const CoreGraphics::QueueType queue);
/// get final rendering semaphore
VkSemaphore GetRenderingSemaphore();

/// Add VkBuffer for late delete
void DelayedDeleteVkBuffer(const VkDevice dev, const VkBuffer buf);
/// Add VkDescriptorPool for late delete, after the sets freed from it in the same frame
void DelayedDeleteVkDescriptorPool(const VkDevice dev, const VkDescriptorPool pool);
/// Add VkDescriptorSetLayout for late delete
void DelayedDeleteVkDescriptorSetLayout(const VkDevice dev, const VkDescriptorSetLayout layout);

/// Get query pool
VkQueryPool GetQueryPool(const CoreGraphics::QueryType query);

/// get queue from index and family
const VkQueue GetQueue(const CoreGraphics::QueueType type, const IndexT index);
/// get currently active queue of type
const VkQueue GetCurrentQueue(const CoreGraphics::QueueType type);

/// Generate or return cached VkPipeline
VkPipeline GetOrCreatePipeline(CoreGraphics::PassId pass, uint subpass, CoreGraphics::RenderPassId renderPass, CoreGraphics::ShaderProgramId program, const CoreGraphics::InputAssemblyKey inputAssembly, const VkGraphicsPipelineCreateInfo& info);
/// Return true if pipeline already exists
CoreGraphics::PipelineId PipelineExists(CoreGraphics::PassId pass, uint subpass, CoreGraphics::RenderPassId renderPass, CoreGraphics::ShaderProgramId program, const CoreGraphics::InputAssemblyKey inputAssembly, const VkGraphicsPipelineCreateInfo& info);
/// Cache a new pipeline
void CachePipeline(CoreGraphics::PassId pass, uint subpass, CoreGraphics::RenderPassId renderPass, CoreGraphics::ShaderProgramId program, const CoreGraphics::InputAssemblyKey inputAssembly, const VkGraphicsPipelineCreateInfo& info, const CoreGraphics::PipelineId pipeline);
/// Invalidate pipeline
void InvalidatePipeline(const CoreGraphics::PipelineId id);

/// perform a set of sparse image binding operations
void SparseTextureBind(const VkImage img, const Util::Array<VkSparseMemoryBind>& opaqueBinds, const Util::Array<VkSparseImageMemoryBind>& pageBinds);
/// Perform a set of sparse binding operations for buffers
void SparseBufferBind(const VkBuffer buf, const Util::Array<VkSparseMemoryBind>& binds);

/// Make the submission the command buffer ends up in wait for a binary semaphore
void AddCmdBufferWaitSemaphore(const CoreGraphics::CmdBufferId cmdBuf, VkSemaphore sem);

/// Clear pending resources
void ClearPending();

/// Handle VK Results
void DeviceLost();

} // namespace Vulkan
