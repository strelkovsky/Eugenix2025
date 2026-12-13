#pragma once

#include <array>
#include <stdexcept>
#include <string>

#include "App/SandboxApp.h"
#include "Render/Vulkan/RenderPass.h"
#include "Render/Vulkan/Synchroniztion.h"

namespace Eugenix::Vulkan
{
	class LegacySampleApp : public SandboxApp
	{
	protected:
		explicit LegacySampleApp(const AppConfig& config = {})
			: SandboxApp(config)
		{
		}

		virtual void prepareSample() = 0;
		virtual void createPipeline() = 0;
		virtual void updateFrame(uint32_t frameIndex) {}
		virtual void recordCommandBuffers(VkCommandBuffer cmdBuffer, uint32_t imageIndex) = 0;
		virtual void destroySample() = 0;

		static void checkResult(VkResult result, const char* operation)
		{
			if (result != VK_SUCCESS)
				throw std::runtime_error(std::string(operation) + " failed, VkResult = " + std::to_string(result));
		}

		VkCommandPool _commandPool{};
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

		std::array<Frame, Swapchain::MAX_FRAMES_IN_FLIGHT> _frames{};
		// Presentation can outlive the graphics fence. Reuse this semaphore by acquired image.
		std::vector<VkSemaphore> _renderFinished;

		bool onInit() final
		{
			VkCommandPoolCreateInfo poolInfo{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
			poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
			poolInfo.queueFamilyIndex = _queueFamilyIndices.graphics.value();
			checkResult(vkCreateCommandPool(_device, &poolInfo, _allocator, &_commandPool), "vkCreateCommandPool");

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
		}
	};
} // namespace Eugenix::Vulkan
