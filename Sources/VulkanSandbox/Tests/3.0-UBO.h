#pragma once

#include <fstream>

#include <glm/gtc/matrix_transform.hpp>

#include "LegacySampleApp.h"
#include "Render/Vulkan/DescriptorSets.h"
#include "Render/Vertex.h"
#include "Render/Vulkan/Pipeline.h"

namespace Eugenix::Vulkan
{
	class UBOApp final : public LegacySampleApp
	{
	protected:
		Status prepareSample() override
		{
			EX_ASSIGN(_vertexBuffer, uploadGeometry(Render::quad_vertices, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT));
			EX_ASSIGN(_indexBuffer, uploadGeometry(Render::quad_indices, VK_BUFFER_USAGE_INDEX_BUFFER_BIT));

			EX_TRY(_uniforms.init(_vk, frameCount(), sizeof(UniformBufferObject), _pipelineCache.catalog.base));
			return createPipelineLayout();
		}

		void destroySample() override
		{
			_uniforms.reset();
		}

	private:
		Status updateFrame(uint32_t frameIndex) override
		{
			const float time = animationTime();

			UniformBufferObject ubo{};
			ubo.model = glm::rotate(glm::mat4(1.0f), time * glm::radians(90.0f), glm::vec3(0.0f, 0.0f, 1.0f));
			ubo.view = glm::lookAt(glm::vec3(2.0f), glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, 1.0f));
			ubo.proj = glm::perspective(glm::radians(45.0f), _swapchain.Extent().width / (float)_swapchain.Extent().height, 0.1f, 10.0f);
			ubo.proj[1][1] *= -1.0f;

			EX_TRY(_uniforms.buffer(frameIndex).write(&ubo, sizeof(ubo)));
			return {};
		}

		Status recordCommandBuffers(VkCommandBuffer cmdBuffer, uint32_t imageIndex) override
		{
			VkClearValue clearColor = { {{0.0f, 0.0f, 0.0f, 1.0f}} };
			VkRenderPassBeginInfo renderPassInfo{ VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
			renderPassInfo.pNext = nullptr;
			renderPassInfo.renderPass = _renderPass;
			renderPassInfo.framebuffer = _swapChainFramebuffers[imageIndex];
			renderPassInfo.renderArea.offset = { 0, 0 };
			renderPassInfo.renderArea.extent = _swapchain.Extent();
			renderPassInfo.clearValueCount = 1;
			renderPassInfo.pClearValues = &clearColor;

			vkCmdBeginRenderPass(cmdBuffer, &renderPassInfo, VK_SUBPASS_CONTENTS_INLINE);
			++_stats.passes;

			bindSamplePipeline(cmdBuffer);

			VkViewport viewport{};
			viewport.x = 0.0f;
			viewport.y = 0.0f;
			viewport.width = static_cast<float>(_swapchain.Extent().width);
			viewport.height = static_cast<float>(_swapchain.Extent().height);

			VkRect2D scissor{};
			scissor.offset = { 0, 0 };
			scissor.extent = _swapchain.Extent();

			vkCmdSetViewport(cmdBuffer, 0, 1, &viewport);
			vkCmdSetScissor(cmdBuffer, 0, 1, &scissor);

			bindVertexBuffer(cmdBuffer, 0, _vertexBuffer, 0);
			bindIndexBuffer(cmdBuffer, _indexBuffer, 0, VK_INDEX_TYPE_UINT16);
			_uniforms.bind(cmdBuffer, _pipelineLayout, _frameIndex);
			_passes.calls.buffer(_uniforms.buffer(_frameIndex).handle(), DrawTrace::Access::Input, 0);
			_stats.bindSet(0, 1);

			issueIndexed(cmdBuffer, static_cast<uint32_t>(Render::quad_indices.size()), 1, 0, 0, 0);
			_stats.draw(static_cast<uint32_t>(Render::quad_indices.size()));
			_ui.draw(cmdBuffer);
			vkCmdEndRenderPass(cmdBuffer);

			return {};
		}

		Status createPipelineLayout()
		{
			EX_ASSIGN(_pipelineLayout, CreatePipelineLayout(_vk.device, _vk.allocator, { _uniforms.layout() }));
			return {};
		}

		Status createPipeline() override
		{
			return createVertexPipeline<Render::Vertex>(
				"UBO/main_ubo.vert", "UBO/main_ubo.frag", VK_FRONT_FACE_COUNTER_CLOCKWISE);
		}

		void resources(ResourceCatalog& list) override
		{
			LegacySampleApp::resources(list);
			list.add("Frame uniforms", &_uniforms.buffer(_frameIndex));
		}

		VkBuffer _vertexBuffer{};
		VkBuffer _indexBuffer{};

		UniformBindings _uniforms;
	};
} // namespace Eugenix::Vulkan
