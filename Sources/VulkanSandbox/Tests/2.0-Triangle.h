#pragma once

#include <fstream>


#include "LegacySampleApp.h"
#include "Render/Vertex.h"
#include "Render/Vulkan/Pipeline.h"

namespace Eugenix::Vulkan
{
	class TriangleApp final : public LegacySampleApp
	{
	protected:
		Status prepareSample() override
		{
			EX_TRY(createPipelineLayout());
			EX_ASSIGN(_vertexBuffer, uploadGeometry(Render::triangleVertices, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT));
			return {};
		}

	private:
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
			issueDraw(cmdBuffer, static_cast<uint32_t>(Render::triangleVertices.size()), 1, 0, 0);
			_stats.draw(static_cast<uint32_t>(Render::triangleVertices.size()));
			_ui.draw(cmdBuffer);
			vkCmdEndRenderPass(cmdBuffer);

			return {};
		}

		Status createPipelineLayout()
		{
			EX_ASSIGN(_pipelineLayout, CreatePipelineLayout(_vk.device, _vk.allocator));
			return {};
		}

		Status createPipeline() override
		{
			return createVertexPipeline<Render::Vertex>(
				"TriangleApp/main.vert", "TriangleApp/main.frag", VK_FRONT_FACE_CLOCKWISE);
		}

		VkBuffer _vertexBuffer{};
	};
} // namespace Eugenix::Vulkan
