#pragma once

#include <fstream>

#include "Engine/IO/IO.h"

#include "LegacySampleApp.h"
#include "Render/Vertex.h"
#include "Render/Vulkan/Pipeline.h"

namespace Eugenix::Vulkan
{
	class TriangleApp final : public LegacySampleApp
	{
	protected:
		void prepareSample() override
		{
			createPipelineLayout();
			_vertexBuffer = uploadGeometry(Render::triangleVertices, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
		}

	private:
		void recordCommandBuffers(VkCommandBuffer cmdBuffer, uint32_t imageIndex) override
		{
			VkCommandBufferBeginInfo beginInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
			beginInfo.pNext = nullptr;
			beginInfo.flags = 0;
			beginInfo.pInheritanceInfo = nullptr;

			if (vkBeginCommandBuffer(cmdBuffer, &beginInfo) != VK_SUCCESS)
				throw std::runtime_error("Failed to begin recording command buffer");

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

			vkCmdBindPipeline(cmdBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, _pipeline);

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
			VkBuffer vertexBuffers[] = { _vertexBuffer };
			VkDeviceSize offsets[] = { 0 };
			vkCmdBindVertexBuffers(cmdBuffer, 0, 1, vertexBuffers, offsets);
			vkCmdDraw(cmdBuffer, static_cast<uint32_t>(Render::triangleVertices.size()), 1, 0, 0);
			vkCmdEndRenderPass(cmdBuffer);

			if (vkEndCommandBuffer(cmdBuffer) != VK_SUCCESS)
				throw std::runtime_error("Failed to record command buffer.");
		}

		void createPipelineLayout()
		{
			_pipelineLayout = CreatePipelineLayout(_device, _allocator);
		}

		void createPipeline() override
		{
			auto vertShaderCode = IO::File::ReadBinary("Shaders/Vulkan/TriangleApp/main.vert.spv");
			auto fragShaderCode = IO::File::ReadBinary("Shaders/Vulkan/TriangleApp/main.frag.spv");

			ShaderModule vertShaderModule(_device, _allocator, vertShaderCode);
			ShaderModule fragShaderModule(_device, _allocator, fragShaderCode);

			std::vector bindings = { Render::Vertex::getBindingDescription() };
			std::vector attributes = { Render::Vertex::getAttributeDescriptions() };

			_pipeline = CreatePipeline(
				_device,
				_allocator,
				{
					{ vertShaderModule.Get(), VK_SHADER_STAGE_VERTEX_BIT,   "main" },
					{ fragShaderModule.Get(), VK_SHADER_STAGE_FRAGMENT_BIT, "main" },
				},
				bindings,
				attributes,
				VK_FRONT_FACE_CLOCKWISE,
				_pipelineLayout,
				_renderPass
			);
		}

		VkBuffer _vertexBuffer{};
	};
} // namespace Eugenix::Vulkan
