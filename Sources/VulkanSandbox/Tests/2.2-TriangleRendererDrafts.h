#pragma once

#include <fstream>

#include "Engine/IO/IO.h"

#include "LegacySampleApp.h"
#include "Render/Vertex.h"
#include "Render/Vulkan/Pipeline.h"

namespace
{
	// TODO : не лучший метод выюбора конфигов 
	// возможно перенести указание конфига в Main и передавать его в конструктор класса приложения
	static Eugenix::Vulkan::AppConfig CreateDraftTriangleConfig()
	{
		Eugenix::Vulkan::AppConfig cfg;
		cfg.vulkan.apiVersion = VK_API_VERSION_1_3;
		cfg.vulkan.enableDynamicRendering = VK_TRUE;
		return cfg;
	}

	class Renderer
	{
	};
}

namespace Eugenix::Vulkan
{
	// TODO : предусмотреть как старт с версией 1.3, так и на версии 1.0 с проверкой наличия расширения, с прокидываний всех нужных зависимостей в instance
	class TriangleRendererApp final : public LegacySampleApp
	{
	public:
		TriangleRendererApp() : LegacySampleApp(CreateDraftTriangleConfig())
		{
		}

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

			VkImage image = _swapchain.Images()[imageIndex];

			// TODO ImageBarrier
			VkImageMemoryBarrier barrierToColor{};
			barrierToColor.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
			barrierToColor.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED; // ок, т.к. ты делаешь CLEAR и тебе не важны старые данные
			barrierToColor.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
			barrierToColor.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barrierToColor.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barrierToColor.image = image;
			barrierToColor.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			barrierToColor.subresourceRange.baseMipLevel = 0;
			barrierToColor.subresourceRange.levelCount = 1;
			barrierToColor.subresourceRange.baseArrayLayer = 0;
			barrierToColor.subresourceRange.layerCount = 1;

			// Раз ты говоришь "oldLayout=UNDEFINED", доступов "до" нет
			barrierToColor.srcAccessMask = 0;
			barrierToColor.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

			vkCmdPipelineBarrier(
				cmdBuffer,
				VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
				VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
				0,
				0, nullptr,
				0, nullptr,
				1, &barrierToColor
			);

			VkClearValue clearColor = { {{0.0f, 0.0f, 0.0f, 1.0f}} };

			// Здесь будет немного больше кода, потому что, то, что мы заполняли раньше в коде создания прохода
			// рендеринга, теперь нужно заполнить здесь.
			VkRenderingInfo passInfo = { VK_STRUCTURE_TYPE_RENDERING_INFO };
			// флаги нужны, если вы хотите разделить один проход рендеринга на две части и выполнить часть работы в других
			// командных буферах и тд.
			//passInfo.flags = ...
			// область рендеринга у нас уже есть (см ниже), поэтому мы просто скопируем ее сюда. 
			passInfo.renderArea.offset = { 0, 0 };
			passInfo.renderArea.extent = _swapchain.Extent();
			// кажется, мы не используем слои.
			passInfo.layerCount = 1;

			VkRenderingAttachmentInfo colorAttachment = { VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
			colorAttachment.imageView = _swapchain.ImageViews()[imageIndex];
			colorAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
			colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
			colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
			colorAttachment.clearValue = clearColor;

			//VkRenderingAttachmentInfo depthAttachment = { VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };

			// теперь, когда RenderPass нет, нам нужно сообщить драйверу, что мы рендерим на определенные цветовые цели.
			passInfo.colorAttachmentCount = 1;
			// итак, у нас есть вывод цвета.
			passInfo.pColorAttachments = &colorAttachment;

			// ???
			//passInfo.pDepthAttachment = &depthAttachment;

			vkCmdBeginRendering(cmdBuffer, &passInfo);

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
			vkCmdEndRendering(cmdBuffer);

			// TODO : ImageBarrier
			VkImageMemoryBarrier barrierToPresent{};
			barrierToPresent.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
			barrierToPresent.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
			barrierToPresent.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
			barrierToPresent.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barrierToPresent.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barrierToPresent.image = image;
			barrierToPresent.subresourceRange = barrierToColor.subresourceRange;
			barrierToPresent.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
			barrierToPresent.dstAccessMask = 0;

			vkCmdPipelineBarrier(
				cmdBuffer,
				VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
				VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
				0,
				0, nullptr,
				0, nullptr,
				1, &barrierToPresent
			);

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

			auto imgFormat = _swapchain.ImageFormat();

			VkPipelineRenderingCreateInfo renderingInfo = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO };
			renderingInfo.colorAttachmentCount = 1;
			renderingInfo.pColorAttachmentFormats = &imgFormat;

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
				VK_NULL_HANDLE,
				renderingInfo
				);
		}

		VkBuffer _vertexBuffer{};
	};
} // namespace Eugenix::Vulkan
