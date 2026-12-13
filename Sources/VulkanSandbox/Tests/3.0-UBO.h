#pragma once

#include <fstream>

#include <glm/gtc/matrix_transform.hpp>

#include "Engine/IO/IO.h"

#include "LegacySampleApp.h"
#include "Render/Vertex.h"
#include "Render/Vulkan/Pipeline.h"

namespace Eugenix::Vulkan
{
	class UBOApp final : public LegacySampleApp
	{
	protected:
		void prepareSample() override
		{
			createDescriptorSetLayout();
			createPipelineLayout();
			createVertexBuffer();
			createIndexBuffer();

			createUniformBuffers();
			createDescriptorPool();
			createDescriptorSets();
		}

		void destroySample() override
		{
			vkDestroyDescriptorPool(_device, _descriptorPool, _allocator);

			for (size_t i = 0; i < Swapchain::MAX_FRAMES_IN_FLIGHT; i++)
			{
				vkDestroyBuffer(_device, uniformBuffers[i], _allocator);
				vkFreeMemory(_device, uniformBuffersMemory[i], _allocator);
			}

			vkDestroyDescriptorSetLayout(_device, _descriptorSetLayout, _allocator);

			vkDestroyBuffer(_device, _vertexBuffer, nullptr);
			vkFreeMemory(_device, _vertexBufferMemory, nullptr);

			vkDestroyBuffer(_device, _indexBuffer, nullptr);
			vkFreeMemory(_device, _indexBufferMemory, nullptr);
		}

	private:
		void updateFrame(uint32_t frameIndex) override
		{
			static auto startTime = std::chrono::high_resolution_clock::now();

			auto currentTime = std::chrono::high_resolution_clock::now();
			float time = std::chrono::duration<float, std::chrono::seconds::period>(currentTime - startTime).count();

			UniformBufferObject ubo{};
			ubo.model = glm::rotate(glm::mat4(1.0f), time * glm::radians(90.0f), glm::vec3(0.0f, 0.0f, 1.0f));
			ubo.view = glm::lookAt(glm::vec3(2.0f), glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, 1.0f));
			ubo.proj = glm::perspective(glm::radians(45.0f), _swapchain.Extent().width / (float)_swapchain.Extent().height, 0.1f, 10.0f);
			ubo.proj[1][1] *= -1.0f;

			memcpy(m_uniformBuffersMapped[frameIndex], &ubo, sizeof(ubo));
		}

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
			vkCmdBindIndexBuffer(cmdBuffer, _indexBuffer, 0, VK_INDEX_TYPE_UINT16);
			vkCmdBindDescriptorSets(cmdBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, _pipelineLayout, 0, 1, &m_descriptorSets[_frameIndex], 0, nullptr);

			vkCmdDrawIndexed(cmdBuffer, static_cast<uint32_t>(Render::quad_indices.size()), 1, 0, 0, 0);
			vkCmdEndRenderPass(cmdBuffer);

			if (vkEndCommandBuffer(cmdBuffer) != VK_SUCCESS)
				throw std::runtime_error("Failed to record command buffer.");
		}

		void createPipelineLayout()
		{
			_pipelineLayout = CreatePipelineLayout(_device, _allocator, { _descriptorSetLayout });
		}

		void createPipeline() override
		{
			auto vertShaderCode = IO::File::ReadBinary("Shaders/Vulkan/UBO/main_ubo.vert.spv");
			auto fragShaderCode = IO::File::ReadBinary("Shaders/Vulkan/UBO/main_ubo.frag.spv");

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
				VK_FRONT_FACE_COUNTER_CLOCKWISE,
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
			VkDeviceSize bufferSize = sizeof(Render::quad_vertices[0]) * Render::quad_vertices.size();

			VkBuffer stagingBuffer;
			VkDeviceMemory stagingBufferMemory;
			createBuffer(bufferSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, stagingBuffer, stagingBufferMemory);

			void* data;
			vkMapMemory(_device, stagingBufferMemory, 0, bufferSize, 0, &data);
			memcpy(data, Render::quad_vertices.data(), (size_t)bufferSize);
			vkUnmapMemory(_device, stagingBufferMemory);

			createBuffer(bufferSize, VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, _vertexBuffer, _vertexBufferMemory);
			copyBuffer(stagingBuffer, _vertexBuffer, bufferSize);

			vkDestroyBuffer(_device, stagingBuffer, nullptr);
			vkFreeMemory(_device, stagingBufferMemory, nullptr);
		}

		void createIndexBuffer()
		{
			VkDeviceSize bufferSize = sizeof(uint16_t) * Render::quad_indices.size();

			VkBuffer stagingBuffer;
			VkDeviceMemory stagingBufferMemory;
			createBuffer(bufferSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, stagingBuffer, stagingBufferMemory);

			void* data;
			vkMapMemory(_device, stagingBufferMemory, 0, bufferSize, 0, &data);
			memcpy(data, Render::quad_indices.data(), (size_t)bufferSize);
			vkUnmapMemory(_device, stagingBufferMemory);

			createBuffer(bufferSize, VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, _indexBuffer, _indexBufferMemory);

			copyBuffer(stagingBuffer, _indexBuffer, bufferSize);

			vkDestroyBuffer(_device, stagingBuffer, _allocator);
			vkFreeMemory(_device, stagingBufferMemory, _allocator);
		}

		void createDescriptorSetLayout()
		{
			std::vector<VkDescriptorSetLayoutBinding> vkBindings
			{
				VkDescriptorSetLayoutBinding{ 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT }
			};

			VkDescriptorSetLayoutCreateInfo layoutInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
			layoutInfo.bindingCount = static_cast<uint32_t>(vkBindings.size());
			layoutInfo.pBindings = vkBindings.data();

			if (vkCreateDescriptorSetLayout(_device, &layoutInfo, nullptr, &_descriptorSetLayout) != VK_SUCCESS)
				throw std::runtime_error("Failed to create descriptor set layout");
		}

		void createUniformBuffers()
		{
			VkDeviceSize bufferSize = sizeof(UniformBufferObject);

			uniformBuffers.resize(Vulkan::Swapchain::MAX_FRAMES_IN_FLIGHT);
			uniformBuffersMemory.resize(Vulkan::Swapchain::MAX_FRAMES_IN_FLIGHT);
			m_uniformBuffersMapped.resize(Vulkan::Swapchain::MAX_FRAMES_IN_FLIGHT);

			for (size_t i = 0; i < Vulkan::Swapchain::MAX_FRAMES_IN_FLIGHT; i++)
			{
				createBuffer(bufferSize, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, uniformBuffers[i], uniformBuffersMemory[i]);
				vkMapMemory(_device, uniformBuffersMemory[i], 0, bufferSize, 0, &m_uniformBuffersMapped[i]);
			}
		}

		void createDescriptorPool()
		{
			std::vector<VkDescriptorPoolSize> poolSizes
			{
				{ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, static_cast<uint32_t>(Vulkan::Swapchain::MAX_FRAMES_IN_FLIGHT) }
			};

			VkDescriptorPoolCreateInfo poolInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
			poolInfo.poolSizeCount = static_cast<uint32_t>(poolSizes.size());
			poolInfo.pPoolSizes = poolSizes.data();
			poolInfo.maxSets = static_cast<uint32_t>(Vulkan::Swapchain::MAX_FRAMES_IN_FLIGHT);
			poolInfo.flags = 0;

			if (vkCreateDescriptorPool(_device, &poolInfo, nullptr, &_descriptorPool) != VK_SUCCESS)
				throw std::runtime_error("Failed to create descriptor pool.");
		}

		void createDescriptorSets()
		{
			std::vector<VkDescriptorSetLayout> layouts(Swapchain::MAX_FRAMES_IN_FLIGHT, _descriptorSetLayout);
			VkDescriptorSetAllocateInfo allocInfo{};
			allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
			allocInfo.descriptorPool = _descriptorPool;
			allocInfo.descriptorSetCount = static_cast<uint32_t>(Swapchain::MAX_FRAMES_IN_FLIGHT);
			allocInfo.pSetLayouts = layouts.data();

			m_descriptorSets.resize(Vulkan::Swapchain::MAX_FRAMES_IN_FLIGHT);
			if (vkAllocateDescriptorSets(_device, &allocInfo, m_descriptorSets.data()) != VK_SUCCESS)
				throw std::runtime_error("Failed to allocate descriptor sets.");

			for (size_t i = 0; i < Vulkan::Swapchain::MAX_FRAMES_IN_FLIGHT; i++)
			{
				VkDescriptorBufferInfo bufferInfo{};
				bufferInfo.buffer = uniformBuffers[i];
				bufferInfo.offset = 0;
				bufferInfo.range = sizeof(UniformBufferObject);

				VkWriteDescriptorSet descriptorWrite{};
				descriptorWrite.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
				descriptorWrite.dstSet = m_descriptorSets[i];
				descriptorWrite.dstBinding = 0;// uniform buffer binding index
				descriptorWrite.dstArrayElement = 0; // first item in array (ubo) to update
				descriptorWrite.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
				descriptorWrite.descriptorCount = 1;
				descriptorWrite.pBufferInfo = &bufferInfo;
				descriptorWrite.pImageInfo = nullptr; // optional
				descriptorWrite.pTexelBufferView = nullptr; // optional

				vkUpdateDescriptorSets(_device, 1, &descriptorWrite, 0, nullptr);
			}
		}

		VkBuffer _vertexBuffer;
		VkDeviceMemory _vertexBufferMemory;

		VkBuffer _indexBuffer;
		VkDeviceMemory _indexBufferMemory;

		VkDescriptorSetLayout _descriptorSetLayout;

		std::vector<VkBuffer> uniformBuffers;
		std::vector<VkDeviceMemory> uniformBuffersMemory;
		std::vector<void*> m_uniformBuffersMapped;

		VkDescriptorPool _descriptorPool;
		std::vector<VkDescriptorSet> m_descriptorSets;
	};
} // namespace Eugenix::Vulkan
