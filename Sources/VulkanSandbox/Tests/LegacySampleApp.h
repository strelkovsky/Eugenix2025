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
		virtual Status prepareSample() { return {}; }
		virtual Status createPipeline() { return {}; }

		template<class Vertex>
		Status createVertexPipeline(const char* vertex, const char* fragment, VkFrontFace frontFace)
		{
			Pipelines::Program program;
			program.vertex = vertex;
			program.fragment = fragment;
			program.cull = VK_CULL_MODE_BACK_BIT;
			program.clockwise = frontFace == VK_FRONT_FACE_CLOCKWISE;
			program.formats[0] = _swapchain.ImageFormat();

			const auto binding = Vertex::getBindingDescription();
			program.vertexLayout.strides[binding.binding] = binding.stride;
			program.vertexLayout.instanced[binding.binding] = binding.inputRate == VK_VERTEX_INPUT_RATE_INSTANCE;
			for (const auto& a : Vertex::getAttributeDescriptions())
				program.vertexLayout.attributes.push_back({ a.location, 0, a.offset, a.binding, a.format });

			EX_ASSIGN(_pipeline, _pipelines.graphics(std::move(program), { _pipelineLayout, _renderPass }));
			return {};
		}

		void bindSamplePipeline(VkCommandBuffer commands)
		{
			bindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, *_pipeline);
		}
		virtual Status updateFrame(uint32_t frameIndex) { return {}; }
		virtual Status recordCommandBuffers(VkCommandBuffer cmdBuffer, uint32_t imageIndex) = 0;
		virtual void destroySample() {}

		template <typename T>
		Result<VkBuffer> uploadGeometry(const std::vector<T>& data, VkBufferUsageFlagBits usage)
		{
			const auto size = sizeof(T) * data.size();
			auto& geometry = _geometry.emplace_back();
			EX_TRY(geometry.init(_vk, size, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
				nullptr, BufferMemory::DeviceLocal));
			EX_TRY(queueGeometry(geometry, data.data()));
			_debug.name(VK_OBJECT_TYPE_BUFFER, geometry.handle(),
				usage == VK_BUFFER_USAGE_INDEX_BUFFER_BIT ? "Geometry indices" : "Geometry vertices");
			return geometry.handle();
		}

		VkRenderPass _renderPass{};
		VkPipelineLayout _pipelineLayout{};
		std::vector<VkFramebuffer> _swapChainFramebuffers;

	private:
		const VkPipeline* _pipeline{};
		std::deque<Buffer> _geometry;
		std::chrono::steady_clock::time_point _animationStart;
		uint64_t _animationFrame{};

		Status initializeResources() final;
		Status createPresentation(bool formatChanged) final;
		void releasePresentation() final;
		Status recordFrame(const FrameContext& frame) final;
		void releaseResources() final;

		Status createFormatResources();
		void destroyFormatResources();
		Status createImageResources();
	};
} // namespace Eugenix::Vulkan
