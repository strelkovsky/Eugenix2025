#pragma once

#include <chrono>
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

		float animationTime() const;
		void resources(ResourceCatalog& list) override;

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

		Result<> initializeResources() final;
		Result<> createPresentation(bool formatChanged) final;
		void releasePresentation() final;
		Result<> recordFrame(const FrameContext& frame, uint32_t imageIndex) final;
		void releaseResources() final;

		Result<> createFormatResources();
		void destroyFormatResources();
		Result<> createImageResources();
		Result<size_t> applyShaders(const fs::path& directory, const std::set<std::string>& changed) final;
	};
} // namespace Eugenix::Vulkan
