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
		Result<> prepareSample() override
		{
			EX_TRY(createPipelineLayout());
			EX_ASSIGN(_vertexBuffer, uploadGeometry(Render::triangleVertices, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT));
			return {};
		}

	private:
		Result<> recordCommandBuffers(VkCommandBuffer cmdBuffer, uint32_t imageIndex) override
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

			bindPipeline(cmdBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, _pipeline);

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

		Result<> createPipelineLayout()
		{
			EX_ASSIGN(_pipelineLayout, CreatePipelineLayout(_vk.device, _vk.allocator));
			return {};
		}

		Result<> createPipeline(VkPipeline& pipeline, const fs::path& directory) override
		{
			ShaderModule vertShaderModule, fragShaderModule;
			EX_TRY(vertShaderModule.load(_vk.device, _vk.allocator, _reload.shaderPath("TriangleApp/main.vert", directory)));
			EX_TRY(fragShaderModule.load(_vk.device, _vk.allocator, _reload.shaderPath("TriangleApp/main.frag", directory)));

			std::vector bindings = { Render::Vertex::getBindingDescription() };
			std::vector attributes = { Render::Vertex::getAttributeDescriptions() };

			EX_ASSIGN(pipeline, CreatePipeline(
				_pipelineCache,
				{
					{ vertShaderModule, VK_SHADER_STAGE_VERTEX_BIT,   "main" },
					{ fragShaderModule, VK_SHADER_STAGE_FRAGMENT_BIT, "main" },
				},
				bindings,
				attributes,
				VK_FRONT_FACE_CLOCKWISE,
				_pipelineLayout,
				_renderPass
			));
			return {};
		}

		VkBuffer _vertexBuffer{};
	};
} // namespace Eugenix::Vulkan
