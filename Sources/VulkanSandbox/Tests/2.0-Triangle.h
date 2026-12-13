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
			createVertexBuffer();
		}

		void destroySample() override
		{
			vkDestroyBuffer(_device, _vertexBuffer, nullptr);
			vkFreeMemory(_device, _vertexBufferMemory, nullptr);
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

			VkShaderModule vertShaderModule = CreateShaderModule(_device, _allocator, vertShaderCode);
			VkShaderModule fragShaderModule = CreateShaderModule(_device, _allocator, fragShaderCode);

			std::vector bindings = { Render::Vertex::getBindingDescription() };
			std::vector attributes = { Render::Vertex::getAttributeDescriptions() };

			_pipeline = CreatePipeline(
				_device,
				_allocator,
				{
					{ vertShaderModule, VK_SHADER_STAGE_VERTEX_BIT,   "main" },
					{ fragShaderModule, VK_SHADER_STAGE_FRAGMENT_BIT, "main" },
				},
				bindings,
				attributes,
				VK_FRONT_FACE_CLOCKWISE,
				_pipelineLayout,
				_renderPass
			);

			vkDestroyShaderModule(_device, vertShaderModule, _allocator);
			vkDestroyShaderModule(_device, fragShaderModule, _allocator);
		}

		//Следует отметить, что в реальных приложениях не предполагается использовать vkAllocateMemoryкаждый отдельный буфер. Максимальное количество одновременных выделений памяти ограничено maxMemoryAllocationCount физическим устройством, которое может быть даже 4096на высокопроизводительном оборудовании, таком как NVIDIA GTX 1080. Правильный способ выделения памяти для большого количества объектов одновременно — это создание пользовательского распределителя памяти, который разделяет одно выделение между множеством различных объектов, используя параметры, offsetкоторые мы рассматривали во многих функциях.
		//Вы можете либо реализовать такой распределитель памяти самостоятельно, либо использовать библиотеку VulkanMemoryAllocator, предоставляемую инициативой GPUOpen.Однако для этого руководства допустимо использовать отдельное выделение памяти для каждого ресурса, поскольку мы пока не будем приближаться к каким - либо из этих ограничений.
		void createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags properties, VkBuffer& buffer, VkDeviceMemory& bufferMemory) 
		{
			const auto bufferInfo = VkBufferCreateInfo
			{
				.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
				.pNext = nullptr,
				.flags = 0,
				.size = size,
				.usage = usage,
				.sharingMode = VK_SHARING_MODE_EXCLUSIVE
			};

			if (vkCreateBuffer(_device, &bufferInfo, _allocator, &buffer) != VK_SUCCESS) 
				throw std::runtime_error("failed to create buffer!");

			VkMemoryRequirements memRequirements;
			vkGetBufferMemoryRequirements(_device, buffer, &memRequirements);

			VkMemoryAllocateInfo allocInfo{};
			allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
			allocInfo.allocationSize = memRequirements.size;
			allocInfo.memoryTypeIndex = findMemoryType(memRequirements.memoryTypeBits, properties);

			if (vkAllocateMemory(_device, &allocInfo, nullptr, &bufferMemory) != VK_SUCCESS)
				throw std::runtime_error("failed to allocate buffer memory!");

			vkBindBufferMemory(_device, buffer, bufferMemory, 0);
		}

		void copyBuffer(VkBuffer srcBuffer, VkBuffer dstBuffer, VkDeviceSize size) 
		{
			VkCommandBufferAllocateInfo allocInfo{};
			allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
			allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
			//Возможно, вам захочется создать отдельный пул команд для таких кратковременных буферов, поскольку реализация может использовать оптимизации выделения памяти. VK_COMMAND_POOL_CREATE_TRANSIENT_BITВ этом случае следует использовать соответствующий флаг при создании пула команд.
			allocInfo.commandPool = _commandPool;
			allocInfo.commandBufferCount = 1;

			VkCommandBuffer commandBuffer;
			vkAllocateCommandBuffers(_device, &allocInfo, &commandBuffer);

			VkCommandBufferBeginInfo beginInfo{};
			beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
			beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

			vkBeginCommandBuffer(commandBuffer, &beginInfo);

			VkBufferCopy copyRegion{};
			copyRegion.srcOffset = 0; // Optional
			copyRegion.dstOffset = 0; // Optional
			copyRegion.size = size;
			vkCmdCopyBuffer(commandBuffer, srcBuffer, dstBuffer, 1, &copyRegion);

			vkEndCommandBuffer(commandBuffer);

			VkSubmitInfo submitInfo{};
			submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
			submitInfo.commandBufferCount = 1;
			submitInfo.pCommandBuffers = &commandBuffer;

			vkQueueSubmit(_graphicsQueue, 1, &submitInfo, VK_NULL_HANDLE);
			//есть два возможных способа дождаться завершения этой передачи. Мы можем использовать «забор» и ждать с помощью vkWaitForFences, или просто дождаться, пока очередь передачи освободится с помощью vkQueueWaitIdle. «Забор» позволит вам запланировать несколько передач одновременно и дождаться их завершения, вместо выполнения каждой по отдельности. Это может дать драйверу больше возможностей для оптимизации.
			vkQueueWaitIdle(_graphicsQueue);

			vkFreeCommandBuffers(_device, _commandPool, 1, &commandBuffer);
		}

		void createVertexBuffer()
		{
			VkDeviceSize bufferSize = sizeof(Render::triangleVertices[0]) * Render::triangleVertices.size();

			VkBuffer stagingBuffer;
			VkDeviceMemory stagingBufferMemory;
			createBuffer(bufferSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, stagingBuffer, stagingBufferMemory);

			void* data;
			vkMapMemory(_device, stagingBufferMemory, 0, bufferSize, 0, &data);
			memcpy(data, Render::triangleVertices.data(), (size_t)bufferSize);
			vkUnmapMemory(_device, stagingBufferMemory);

			createBuffer(bufferSize, VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, _vertexBuffer, _vertexBufferMemory);
			copyBuffer(stagingBuffer, _vertexBuffer, bufferSize);

			vkDestroyBuffer(_device, stagingBuffer, nullptr);
			vkFreeMemory(_device, stagingBufferMemory, nullptr);
		}

		VkBuffer _vertexBuffer;
		VkDeviceMemory _vertexBufferMemory;
	};
} // namespace Eugenix::Vulkan
