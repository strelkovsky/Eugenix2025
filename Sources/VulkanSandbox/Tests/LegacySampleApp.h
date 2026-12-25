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

		float animationTime() const
		{
			if (_fixedStep > 0)
				return _fixedStep * _animationFrame;
			return std::chrono::duration<float>(std::chrono::steady_clock::now() - _animationStart).count();
		}

		void resources(ResourceCatalog& list) override
		{
			for (auto& buffer : _geometry)
				list.add(std::format("{} geometry", ResourceCatalog::type(buffer)), &buffer);
		}

		virtual void onUiAttached() {}
		virtual Result<> prepareSample() { return {}; }
		virtual Result<> createPipeline(VkPipeline&, const fs::path&) { return {}; }
		virtual Result<> updateFrame(uint32_t frameIndex) { return {}; }
		virtual Result<> recordCommandBuffers(VkCommandBuffer cmdBuffer, uint32_t imageIndex) = 0;
		virtual void destroySample() {}

		template <typename T>
		Result<VkBuffer> uploadGeometry(const std::vector<T>& data, VkBufferUsageFlagBits usage)
		{
			const auto size = sizeof(T) * data.size();
			auto& geometry = _geometry.emplace_back();
			EX_TRY(geometry.init(_device, _deviceMemoryProperties, size, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
				nullptr, BufferMemory::DeviceLocal));
			EX_TRY(queueGeometry(geometry, data.data()));
			_debug.name(VK_OBJECT_TYPE_BUFFER, geometry.handle(),
				usage == VK_BUFFER_USAGE_INDEX_BUFFER_BIT ? "Geometry indices" : "Geometry vertices");
			return geometry.handle();
		}

		VkRenderPass _renderPass{};
		VkPipelineLayout _pipelineLayout{};
		VkPipeline _pipeline{};
		std::vector<VkFramebuffer> _swapChainFramebuffers;

	private:
		std::deque<Buffer> _geometry;
		std::chrono::steady_clock::time_point _animationStart;
		uint64_t _animationFrame{};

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
			EX_TRY(createImageResources());
			EX_TRY(attachUi(_renderPass));
			onUiAttached();
			return {};
		}

		Result<> createFormatResources()
		{
			if (!_config.vulkan.enableDynamicRendering)
				EX_ASSIGN(_renderPass, DefaultRenderPass(_device, _allocator, _swapchain.ImageFormat()));

			EX_TRY(createPipeline(_pipeline, _reload.directory()));
			_debug.name(VK_OBJECT_TYPE_PIPELINE, _pipeline, _config.window.title.c_str());
			_debug.name(VK_OBJECT_TYPE_RENDER_PASS, _renderPass, "Main render pass");
			return {};
		}

		Result<size_t> applyShaders(const fs::path& directory, const std::set<std::string>& changed) final
		{
			if (!_pipeline || changed.empty())
				return 0;

			VkPipeline replacement{};
			EX_TRY(createPipeline(replacement, directory));
			auto ready = waitForFrames();
			if (ready)
			{
				std::swap(_pipeline, replacement);
				_debug.name(VK_OBJECT_TYPE_PIPELINE, _pipeline, _config.window.title.c_str());
			}
			vkDestroyPipeline(_device, replacement, _allocator);
			EX_TRY(ready);
			return 1;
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
			EX_TRY(updateUi());
			if (!_animationFrame)
				_animationStart = std::chrono::steady_clock::now();
			EX_TRY(updateFrame(_frameIndex));
			++_animationFrame;
			// Legacy samples draw ImGui inside their single render pass.
			if (_passes.recording())
			{
				_passes.begin(frame.commands, _stats.drawCalls, _config.window.title);
				_passes.backbuffer();
				ResourceCatalog list;
				resources(list);
				for (const auto& entry : list.entries)
					if (entry.image)
						_passes.image(entry.image, PassInspector::Access::Input);
					else
						_passes.buffer(entry.buffer->handle());
			}
			EX_TRY(recordCommandBuffers(frame.commands, imageIndex));
			_passes.end(frame.commands, _stats.drawCalls);
			inspectFrame(frame.commands);
			return {};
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
