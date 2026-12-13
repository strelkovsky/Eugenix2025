#pragma once

#include <deque>
#include <string>

#include "VulkanSampleApp.h"
#include "Render/Vulkan/Pipeline.h"
#include "Render/Vulkan/RenderPass.h"
#include "Render/Vulkan/Buffer.h"

namespace Eugenix::Vulkan
{
	class LegacySampleApp : public VulkanSampleApp
	{
	protected:
		explicit LegacySampleApp(const AppConfig& config = {})
			: VulkanSampleApp(config, Swapchain::MAX_FRAMES_IN_FLIGHT)
		{
		}

		virtual Result<> prepareSample() { return {}; }
		virtual Result<> createPipeline() { return {}; }
		virtual Result<> updateFrame(uint32_t frameIndex) { return {}; }
		virtual Result<> recordCommandBuffers(VkCommandBuffer cmdBuffer, uint32_t imageIndex) = 0;
		virtual void destroySample() {}

		// Transfer commands only run during preparation. The staging data must outlive the submission.
		template <typename Record>
		Result<> submitUpload(Record record)
		{
			VkCommandBufferAllocateInfo alloc{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
			alloc.commandPool = _commandPool;
			alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
			alloc.commandBufferCount = 1;

			VkCommandBuffer cmd{};
			EX_TRY(checkResult(vkAllocateCommandBuffers(_device, &alloc, &cmd), "vkAllocateCommandBuffers"));
			VkCommandBufferBeginInfo begin{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
			begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
			EX_TRY(checkResult(vkBeginCommandBuffer(cmd, &begin), "vkBeginCommandBuffer"));
			EX_TRY(record(cmd));
			EX_TRY(checkResult(vkEndCommandBuffer(cmd), "vkEndCommandBuffer"));

			VkSubmitInfo submit{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
			submit.commandBufferCount = 1;
			submit.pCommandBuffers = &cmd;
			EX_TRY(checkResult(vkQueueSubmit(_graphicsQueue, 1, &submit, VK_NULL_HANDLE), "vkQueueSubmit"));
			EX_TRY(checkResult(vkQueueWaitIdle(_graphicsQueue), "vkQueueWaitIdle"));
			vkFreeCommandBuffers(_device, _commandPool, 1, &cmd);
			return {};
		}

		template <typename T>
		Result<VkBuffer> uploadGeometry(const std::vector<T>& data, VkBufferUsageFlagBits usage)
		{
			const auto size = sizeof(T) * data.size();
			Buffer staging;
			EX_TRY(staging.init(_device, _deviceMemoryProperties, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, data.data()));

			auto& geometry = _geometry.emplace_back();
			EX_TRY(geometry.init(_device, _deviceMemoryProperties, size, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
				nullptr, BufferMemory::DeviceLocal));
			EX_TRY(submitUpload([&](VkCommandBuffer cmd) -> Result<>
			{
				EX_TRY(staging.copyTo(cmd, geometry));

				VkMemoryBarrier barrier{ VK_STRUCTURE_TYPE_MEMORY_BARRIER };
				barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
				barrier.dstAccessMask = usage == VK_BUFFER_USAGE_INDEX_BUFFER_BIT
					? VK_ACCESS_INDEX_READ_BIT : VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
				vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT,
					0, 1, &barrier, 0, nullptr, 0, nullptr);
				return {};
			}));
			return geometry.handle();
		}

		VkRenderPass _renderPass{};
		VkPipelineLayout _pipelineLayout{};
		VkPipeline _pipeline{};
		std::vector<VkFramebuffer> _swapChainFramebuffers;

	private:
		std::deque<Buffer> _geometry;

		Result<> initializeResources() final
		{
			return prepareSample();
		}

		Result<> createPresentation(bool formatChanged) final
		{
			if (formatChanged)
			{
				destroyFormatResources();
				EX_TRY(createFormatResources());
			}
			return createImageResources();
		}

		Result<> createFormatResources()
		{
			if (!_config.vulkan.enableDynamicRendering)
				EX_ASSIGN(_renderPass, DefaultRenderPass(_device, _allocator, _swapchain.ImageFormat()));

			EX_TRY(createPipeline());
			return {};
		}

		void destroyFormatResources()
		{
			vkDestroyPipeline(_device, _pipeline, _allocator);
			vkDestroyRenderPass(_device, _renderPass, _allocator);
			_pipeline = VK_NULL_HANDLE;
			_renderPass = VK_NULL_HANDLE;
		}

		Result<> createImageResources()
		{
			if (_config.vulkan.enableDynamicRendering)
				return {};

			_swapChainFramebuffers.resize(_swapchain.ImageCount());
			VkFramebufferCreateInfo info{ VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
			info.renderPass = _renderPass;
			info.attachmentCount = 1;
			info.width = _swapchain.Extent().width;
			info.height = _swapchain.Extent().height;
			info.layers = 1;

			for (size_t i = 0; i < _swapChainFramebuffers.size(); ++i)
			{
				info.pAttachments = &_swapchain.ImageViews()[i];
				VkFramebuffer framebuffer{};
				EX_TRY(checkResult(vkCreateFramebuffer(_device, &info, _allocator, &framebuffer), "vkCreateFramebuffer"));
				_swapChainFramebuffers[i] = framebuffer;
			}
			return {};
		}

		void releasePresentation() final
		{
			for (auto framebuffer : _swapChainFramebuffers)
				vkDestroyFramebuffer(_device, framebuffer, _allocator);
			_swapChainFramebuffers.clear();
		}

		Result<> recordFrame(const FrameContext& frame, uint32_t imageIndex) final
		{
			EX_TRY(updateFrame(_frameIndex));
			return recordCommandBuffers(frame.commands, imageIndex);
		}

		void releaseResources() final
		{
			destroyFormatResources();
			vkDestroyPipelineLayout(_device, _pipelineLayout, _allocator);
			destroySample();

			_geometry.clear();
		}
	};
} // namespace Eugenix::Vulkan
