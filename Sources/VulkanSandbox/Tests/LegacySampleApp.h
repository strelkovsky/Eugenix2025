#pragma once

#include <array>
#include <stdexcept>
#include <string>

#include "App/SandboxApp.h"
#include "Render/Vulkan/Pipeline.h"
#include "Render/Vulkan/RenderPass.h"
#include "Render/Vulkan/Synchroniztion.h"
#include "Tutorials/Buffer.h"

namespace Eugenix::Vulkan
{
	class LegacySampleApp : public SandboxApp
	{
	protected:
		explicit LegacySampleApp(const AppConfig& config = {})
			: SandboxApp(config)
		{
			_config.vulkan.cleanupPartialInit = true;
			_config.vulkan.waitIdlePerFrame = false;
		}

		virtual void prepareSample() {}
		virtual void createPipeline() {}
		virtual void updateFrame(uint32_t frameIndex) {}
		virtual void recordCommandBuffers(VkCommandBuffer cmdBuffer, uint32_t imageIndex) = 0;
		virtual void destroySample() {}

		static void checkResult(VkResult result, const char* operation)
		{
			if (result != VK_SUCCESS)
				throw std::runtime_error(std::string(operation) + " failed, VkResult = " + std::to_string(result));
		}

		// Transfer commands only run during preparation. The staging data must outlive the submission.
		template <typename Record>
		void submitUpload(Record record)
		{
			VkCommandBufferAllocateInfo alloc{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
			alloc.commandPool = _commandPool;
			alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
			alloc.commandBufferCount = 1;

			VkCommandBuffer cmd{};
			checkResult(vkAllocateCommandBuffers(_device, &alloc, &cmd), "vkAllocateCommandBuffers");
			VkCommandBufferBeginInfo begin{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
			begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
			checkResult(vkBeginCommandBuffer(cmd, &begin), "vkBeginCommandBuffer");
			record(cmd);
			checkResult(vkEndCommandBuffer(cmd), "vkEndCommandBuffer");

			VkSubmitInfo submit{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
			submit.commandBufferCount = 1;
			submit.pCommandBuffers = &cmd;
			checkResult(vkQueueSubmit(_graphicsQueue, 1, &submit, VK_NULL_HANDLE), "vkQueueSubmit");
			checkResult(vkQueueWaitIdle(_graphicsQueue), "vkQueueWaitIdle");
			vkFreeCommandBuffers(_device, _commandPool, 1, &cmd);
		}

		template <typename T>
		VkBuffer uploadGeometry(const std::vector<T>& data, VkBufferUsageFlagBits usage)
		{
			const auto size = sizeof(T) * data.size();
			Tutorial::Buffer staging(_device, _deviceMemoryProperties, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, data.data());

			VkBufferCreateInfo info{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
			info.size = size;
			info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | usage;
			info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

			// Retain each successful allocation even if the next initialization step fails.
			auto& geometry = _geometry.emplace_back();
			VkBuffer buffer{};
			checkResult(vkCreateBuffer(_device, &info, nullptr, &buffer), "vkCreateBuffer");
			geometry.buffer = buffer;
			VkMemoryRequirements requirements{};
			vkGetBufferMemoryRequirements(_device, buffer, &requirements);
			geometry.memory = Tutorial::allocateMemory(_device, _deviceMemoryProperties, requirements,
				VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
			checkResult(vkBindBufferMemory(_device, buffer, geometry.memory, 0), "vkBindBufferMemory");

			submitUpload([&](VkCommandBuffer cmd)
			{
				VkBufferCopy region{ 0, 0, size };
				vkCmdCopyBuffer(cmd, staging.handle(), buffer, 1, &region);

				VkMemoryBarrier barrier{ VK_STRUCTURE_TYPE_MEMORY_BARRIER };
				barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
				barrier.dstAccessMask = usage == VK_BUFFER_USAGE_INDEX_BUFFER_BIT
					? VK_ACCESS_INDEX_READ_BIT : VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
				vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT,
					0, 1, &barrier, 0, nullptr, 0, nullptr);
			});
			return buffer;
		}

		class ShaderModule
		{
		public:
			ShaderModule(VkDevice device, const VkAllocationCallbacks* allocator, const std::vector<char>& code)
				: _device(device), _allocator(allocator), _module(CreateShaderModule(device, allocator, code))
			{
			}

			ShaderModule(const ShaderModule&) = delete;
			ShaderModule& operator=(const ShaderModule&) = delete;

			~ShaderModule()
			{
				vkDestroyShaderModule(_device, _module, _allocator);
			}

			VkShaderModule Get() const { return _module; }

		private:
			VkDevice _device;
			const VkAllocationCallbacks* _allocator;
			VkShaderModule _module;
		};

		VkRenderPass _renderPass{};
		VkPipelineLayout _pipelineLayout{};
		VkPipeline _pipeline{};
		std::vector<VkFramebuffer> _swapChainFramebuffers;
		uint32_t _frameIndex{};

	private:
		// A frame slot can be reused once its graphics submission has completed.
		struct Frame
		{
			VkCommandBuffer commands{};
			VkSemaphore imageAvailable{};
			VkFence completed{};
		};

		VkCommandPool _commandPool{};
		std::vector<Buffer> _geometry;
		std::array<Frame, Swapchain::MAX_FRAMES_IN_FLIGHT> _frames{};
		// Presentation can outlive the graphics fence. Reuse this semaphore by acquired image.
		std::vector<VkSemaphore> _renderFinished;

		bool onInit() final
		{
			VkCommandPoolCreateInfo poolInfo{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
			poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
			poolInfo.queueFamilyIndex = _queueFamilyIndices.graphics.value();
			VkCommandPool pool{};
			checkResult(vkCreateCommandPool(_device, &poolInfo, _allocator, &pool), "vkCreateCommandPool");
			_commandPool = pool;

			VkCommandBufferAllocateInfo allocInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
			allocInfo.commandPool = _commandPool;
			allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
			allocInfo.commandBufferCount = 1;

			for (auto& frame : _frames)
			{
				checkResult(vkAllocateCommandBuffers(_device, &allocInfo, &frame.commands), "vkAllocateCommandBuffers");
				frame.imageAvailable = CreateSemaphore(_device, _allocator);
				frame.completed = CreateFence(_device, _allocator, VK_FENCE_CREATE_SIGNALED_BIT);
			}

			prepareSample();
			createFormatResources();
			createImageResources();
			return true;
		}

		void createFormatResources()
		{
			if (!_config.vulkan.enableDynamicRendering)
				_renderPass = DefaultRenderPass(_device, _allocator, _swapchain.ImageFormat());

			createPipeline();
		}

		void destroyFormatResources()
		{
			vkDestroyPipeline(_device, _pipeline, _allocator);
			vkDestroyRenderPass(_device, _renderPass, _allocator);
			_pipeline = VK_NULL_HANDLE;
			_renderPass = VK_NULL_HANDLE;
		}

		void createImageResources()
		{
			_renderFinished.resize(_swapchain.ImageCount());
			for (auto& semaphore : _renderFinished)
				semaphore = CreateSemaphore(_device, _allocator);

			if (_config.vulkan.enableDynamicRendering)
				return;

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
				checkResult(vkCreateFramebuffer(_device, &info, _allocator, &framebuffer), "vkCreateFramebuffer");
				_swapChainFramebuffers[i] = framebuffer;
			}
		}

		void destroyImageResources()
		{
			for (auto framebuffer : _swapChainFramebuffers)
				vkDestroyFramebuffer(_device, framebuffer, _allocator);
			_swapChainFramebuffers.clear();

			for (auto semaphore : _renderFinished)
				vkDestroySemaphore(_device, semaphore, _allocator);
			_renderFinished.clear();
		}

		void recreateSwapchain()
		{
			while (!_window.ShouldClose())
			{
				int width{}, height{};
				glfwGetFramebufferSize(_window.GetGLFWWindow(), &width, &height);
				if (width > 0 && height > 0)
					break;

				glfwWaitEvents();
			}
			if (_window.ShouldClose())
				return;

			checkResult(vkDeviceWaitIdle(_device), "vkDeviceWaitIdle");
			const auto oldFormat = _swapchain.ImageFormat();
			destroyImageResources();
			_swapchain.Destroy(_device, _allocator);

			if (!_swapchain.Create(_physicalDevice, _device, _surface, _window, _queueFamilyIndices,
				_allocator, _config.vulkan.forcedImageUsage, _config.vulkan.forcedPresentMode))
				throw std::runtime_error("Failed to recreate swapchain.");

			if (_swapchain.ImageFormat() != oldFormat)
			{
				destroyFormatResources();
				createFormatResources();
			}

			createImageResources();
			_window.ResetResizeFlag();
		}

		void onRender() final
		{
			if (_window.ShouldClose())
				return;

			if (_window.WasResized())
			{
				recreateSwapchain();
				return;
			}

			const auto& frame = _frames[_frameIndex];
			checkResult(vkWaitForFences(_device, 1, &frame.completed, VK_TRUE, UINT64_MAX), "vkWaitForFences");

			uint32_t imageIndex{};
			const auto acquired = vkAcquireNextImageKHR(_device, _swapchain.MativeHandle(), UINT64_MAX,
				frame.imageAvailable, VK_NULL_HANDLE, &imageIndex);
			if (acquired == VK_ERROR_OUT_OF_DATE_KHR)
			{
				recreateSwapchain();
				return;
			}
			if (acquired != VK_SUBOPTIMAL_KHR)
				checkResult(acquired, "vkAcquireNextImageKHR");

			updateFrame(_frameIndex);
			checkResult(vkResetCommandBuffer(frame.commands, 0), "vkResetCommandBuffer");
			recordCommandBuffers(frame.commands, imageIndex);

			const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
			VkSubmitInfo submit{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
			submit.waitSemaphoreCount = 1;
			submit.pWaitSemaphores = &frame.imageAvailable;
			submit.pWaitDstStageMask = &waitStage;
			submit.commandBufferCount = 1;
			submit.pCommandBuffers = &frame.commands;
			submit.signalSemaphoreCount = 1;
			submit.pSignalSemaphores = &_renderFinished[imageIndex];

			// A skipped acquire must leave the fence signaled.
			checkResult(vkResetFences(_device, 1, &frame.completed), "vkResetFences");
			checkResult(vkQueueSubmit(_graphicsQueue, 1, &submit, frame.completed), "vkQueueSubmit");

			const auto presented = _swapchain.Present(_device, _presentQueue, { _renderFinished[imageIndex] }, imageIndex);
			if (presented != VK_ERROR_OUT_OF_DATE_KHR && presented != VK_SUBOPTIMAL_KHR)
				checkResult(presented, "vkQueuePresentKHR");

			if (presented != VK_SUCCESS || acquired == VK_SUBOPTIMAL_KHR)
				recreateSwapchain();

			_frameIndex = (_frameIndex + 1) % Swapchain::MAX_FRAMES_IN_FLIGHT;
		}

		void onCleanup() final
		{
			vkDestroyCommandPool(_device, _commandPool, _allocator);
			for (const auto& frame : _frames)
			{
				vkDestroySemaphore(_device, frame.imageAvailable, _allocator);
				vkDestroyFence(_device, frame.completed, _allocator);
			}

			destroyImageResources();
			destroyFormatResources();
			vkDestroyPipelineLayout(_device, _pipelineLayout, _allocator);
			destroySample();

			for (const auto& geometry : _geometry)
			{
				vkDestroyBuffer(_device, geometry.buffer, nullptr);
				vkFreeMemory(_device, geometry.memory, nullptr);
			}
			_geometry.clear();
		}
	};
} // namespace Eugenix::Vulkan
