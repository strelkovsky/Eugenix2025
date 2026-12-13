#pragma once

#include <fstream>

#include <glm/gtc/matrix_transform.hpp>

#include <memory>
#include <stb_image.h>

#include "Engine/IO/IO.h"

#include "App/SandboxApp.h"
#include "Render/Vertex.h"
#include "Render/Vulkan/Pipeline.h"
#include "Render/Vulkan/RenderPass.h"
#include "Render/Vulkan/Synchroniztion.h"

namespace
{
	static Eugenix::Vulkan::AppConfig CreateConfig2()
	{
		Eugenix::Vulkan::AppConfig cfg;
		cfg.vulkan.enableSamplerAnisotropy = true;
		return cfg;
	}
}

namespace Eugenix::Vulkan
{
	class TexturedApp final : public SandboxApp
	{
	public:
		TexturedApp() : SandboxApp(CreateConfig2())
		{

		}
	protected:

		bool onInit() override
		{
			createRenderPass();
			createDescriptorSetLayout();
			createPipelineLayout();
			createPipeline();
			createFramebuffers();
			createCommandPool();
			createVertexBuffer();
			createIndexBuffer();
			createCommandBuffers();
			createSyncObjects(); // TODO : store in Swapchain?..

			createTextureImage();
			createTextureImageView();
			createTextureSampler();

			createUniformBuffers();
			createDescriptorPool();
			createDescriptorSets();

			m_currentFrame = 0;

			return true;
		}

		void onCleanup() override
		{
			vkDestroyDescriptorPool(_device, _descriptorPool, _allocator);

			for (size_t i = 0; i < Swapchain::MAX_FRAMES_IN_FLIGHT; i++)
			{
				vkDestroyBuffer(_device, uniformBuffers[i], _allocator);
				vkFreeMemory(_device, uniformBuffersMemory[i], _allocator);
			}

			vkDestroyDescriptorSetLayout(_device, _descriptorSetLayout, _allocator);

			for (size_t i = 0; i < Swapchain::MAX_FRAMES_IN_FLIGHT; i++)
			{
				vkDestroySemaphore(_device, m_imageAvailableSemaphores[i], _allocator);
				vkDestroyFence(_device, m_InFlightFences[i], _allocator);
			}
			;
			for (size_t i = 0; i < _swapchain.ImageCount(); i++)
			{
				vkDestroySemaphore(_device, m_renderFinishedSemaphores[i], _allocator);
			}

			vkDestroyBuffer(_device, _vertexBuffer, nullptr);
			vkFreeMemory(_device, _vertexBufferMemory, nullptr);

			vkDestroyBuffer(_device, _indexBuffer, nullptr);
			vkFreeMemory(_device, _indexBufferMemory, nullptr);

			vkDestroyCommandPool(_device, _commandPool, _allocator);

			vkDestroyImageView(_device, m_textureImageView, _allocator);
			vkDestroyImage(_device, m_textureImage, _allocator);
			vkFreeMemory(_device, m_textureImageMemory, _allocator);
			vkDestroySampler(_device, _textureSampler, _allocator);

			for (auto framebuffer : _swapChainFramebuffers)
			{
				vkDestroyFramebuffer(_device, framebuffer, _allocator);
			}

			vkDestroyRenderPass(_device, _renderPass, _allocator);

			vkDestroyPipelineLayout(_device, _pipelineLayout, _allocator);
			vkDestroyPipeline(_device, _pipeline, _allocator);
		}

		void onUpdate(float deltaTime) override
		{
		}

		void updateUniformBuffers(uint32_t currentImage)
		{
			static auto startTime = std::chrono::high_resolution_clock::now();

			auto currentTime = std::chrono::high_resolution_clock::now();
			float time = std::chrono::duration<float, std::chrono::seconds::period>(currentTime - startTime).count();

			UniformBufferObject ubo{};
			ubo.model = glm::rotate(glm::mat4(1.0f), time * glm::radians(90.0f), glm::vec3(0.0f, 0.0f, 1.0f));
			ubo.view = glm::lookAt(glm::vec3(2.0f), glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, 1.0f));
			ubo.proj = glm::perspective(glm::radians(45.0f), _swapchain.Extent().width / (float)_swapchain.Extent().height, 0.1f, 10.0f);
			ubo.proj[1][1] *= -1.0f;

			memcpy(m_uniformBuffersMapped[currentImage], &ubo, sizeof(ubo));
		}

		void onRender() override
		{
			vkWaitForFences(_device, 1, &m_InFlightFences[m_currentFrame], VK_TRUE, UINT64_MAX);

			uint32_t imageIndex{};
			VkResult res = vkAcquireNextImageKHR(_device, _swapchain.MativeHandle(), UINT64_MAX, m_imageAvailableSemaphores[m_currentFrame], VK_NULL_HANDLE, &imageIndex);
			if (res == VK_ERROR_OUT_OF_DATE_KHR)
			{
				recreateSwapchain();
				return;
			}

			updateUniformBuffers(m_currentFrame);

			vkResetFences(_device, 1, &m_InFlightFences[m_currentFrame]);

			vkResetCommandBuffer(_commandBuffers[m_currentFrame], 0);
			recordCommandBuffers(_commandBuffers[m_currentFrame], imageIndex);

			VkSemaphore waitSemaphores[] = { m_imageAvailableSemaphores[m_currentFrame] };
			VkSemaphore signalSemaphores[] = { m_renderFinishedSemaphores[imageIndex] };
			VkPipelineStageFlags waitStages[] = { VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT };
			VkSubmitInfo submitInfo{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
			submitInfo.pNext = nullptr;
			submitInfo.waitSemaphoreCount = 1;
			submitInfo.pWaitSemaphores = waitSemaphores;
			submitInfo.pWaitDstStageMask = waitStages;
			submitInfo.commandBufferCount = 1;
			submitInfo.pCommandBuffers = &_commandBuffers[m_currentFrame];
			submitInfo.signalSemaphoreCount = 1;
			submitInfo.pSignalSemaphores = signalSemaphores;

			if (vkQueueSubmit(_graphicsQueue, 1, &submitInfo, m_InFlightFences[m_currentFrame]) != VK_SUCCESS)
				throw std::runtime_error("Failed to subit draw command buffer.");

			res = _swapchain.Present(_device, _presentQueue, { m_renderFinishedSemaphores[imageIndex] }, imageIndex);

			if (res == VK_ERROR_OUT_OF_DATE_KHR || res == VK_SUBOPTIMAL_KHR)
			{
				recreateSwapchain();
			}
			else if (res != VK_SUCCESS)
				throw std::runtime_error("Failed to present swap chain image.");

			m_currentFrame = (m_currentFrame + 1) % Vulkan::Swapchain::MAX_FRAMES_IN_FLIGHT;
		}

	private:
		// Сейчас пересоздаются только свапчейн и фреймбуферы.
		// RenderPass и Pipeline остаются прежними (завязан на старый RenderPass)
		// Это ок, если
		//  - не меняется формат изображения свапчейна (другой монитор, HDR, смена режима).
		//  - размер вьюпорта задается динамически (это уже сделано, мы используем DynamicStates).
		// Более правильный путь - отслеживать эти события и при необходимости пересоздавать и RenderPass с Pipeline.
		void recreateSwapchain()
		{
			// FIXME : нужл в платформе быть подписанным на событие изменения фреймбуффера окна и брать здесь оттуда Platform::extent
			int width = 0;
			int height = 0;
			glfwGetFramebufferSize(_window.GetGLFWWindow(), &width, &height);
			while (width == 0 || height == 0)
			{
				glfwGetFramebufferSize(_window.GetGLFWWindow(), &width, &height);
				glfwWaitEvents();
			}

			vkDeviceWaitIdle(_device);

			_swapchain.Destroy(_device, _allocator);
			for (auto framebuffer : _swapChainFramebuffers)
			{
				vkDestroyFramebuffer(_device, framebuffer, _allocator);
			}

			_swapchain.Create(
				_physicalDevice,
				_device,
				_surface,
				_window,
				_queueFamilyIndices,
				_allocator);

			createFramebuffers();
		}

		void recordCommandBuffers(VkCommandBuffer cmdBuffer, uint32_t imageIndex)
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
			vkCmdBindDescriptorSets(cmdBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, _pipelineLayout, 0, 1, &m_descriptorSets[m_currentFrame], 0, nullptr);

			vkCmdDrawIndexed(cmdBuffer, static_cast<uint32_t>(Render::quad_indices.size()), 1, 0, 0, 0);
			vkCmdEndRenderPass(cmdBuffer);

			if (vkEndCommandBuffer(cmdBuffer) != VK_SUCCESS)
				throw std::runtime_error("Failed to record command buffer.");
		}

		void createRenderPass()
		{
			_renderPass = DefaultRenderPass(_device, _allocator, _swapchain.ImageFormat());
		}

		void createPipelineLayout()
		{
			_pipelineLayout = CreatePipelineLayout(_device, _allocator, { _descriptorSetLayout });
		}

		void createPipeline()
		{
			auto vertShaderCode = IO::File::ReadBinary("Shaders/Vulkan/UBO/main_ubo_textured.vert.spv");
			auto fragShaderCode = IO::File::ReadBinary("Shaders/Vulkan/UBO/main_ubo_textured.frag.spv");

			VkShaderModule vertShaderModule = CreateShaderModule(_device, _allocator, vertShaderCode);
			VkShaderModule fragShaderModule = CreateShaderModule(_device, _allocator, fragShaderCode);

			std::vector bindings = { Render::VertexUV::getBindingDescription() };
			std::vector attributes = { Render::VertexUV::getAttributeDescriptions() };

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

		void createFramebuffers()
		{
			const uint32_t imageCount = _swapchain.ImageCount();

			_swapChainFramebuffers.resize(imageCount);
			for (size_t i = 0; i < imageCount; i++)
			{
				const auto framebufferInfo = VkFramebufferCreateInfo
				{
					.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
					.pNext = nullptr,
					.flags = 0,
					.renderPass = _renderPass,
					.attachmentCount = 1,
					.pAttachments = &_swapchain.ImageViews()[i],
					.width = _swapchain.Extent().width,
					.height = _swapchain.Extent().height,
					.layers = 1
				};

				if (vkCreateFramebuffer(_device, &framebufferInfo, _allocator, &_swapChainFramebuffers[i]) != VK_SUCCESS)
					throw std::runtime_error("Failed to create framebuffer.");
			}
		}

		void createCommandPool()
		{
			const auto poolInfo = VkCommandPoolCreateInfo
			{
				.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
				.pNext = nullptr,
				.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
				.queueFamilyIndex = _queueFamilyIndices.graphics.value()
			};

			if (vkCreateCommandPool(_device, &poolInfo, nullptr, &_commandPool) != VK_SUCCESS)
				throw std::runtime_error("Failed to create command pool.");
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
			VkDeviceSize bufferSize = sizeof(Render::quad_vertices_uv[0]) * Render::quad_vertices_uv.size();

			VkBuffer stagingBuffer;
			VkDeviceMemory stagingBufferMemory;
			createBuffer(bufferSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, stagingBuffer, stagingBufferMemory);

			void* data;
			vkMapMemory(_device, stagingBufferMemory, 0, bufferSize, 0, &data);
			memcpy(data, Render::quad_vertices_uv.data(), (size_t)bufferSize);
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

		void createCommandBuffers()
		{
			const uint32_t imageCount = _swapchain.ImageCount();

			_commandBuffers.resize(imageCount);

			VkCommandBufferAllocateInfo allocInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
			allocInfo.pNext = nullptr;
			allocInfo.commandPool = _commandPool;
			allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
			allocInfo.commandBufferCount = imageCount;

			if (vkAllocateCommandBuffers(_device, &allocInfo, _commandBuffers.data()) != VK_SUCCESS)
				throw std::runtime_error("Failed to create command buffers.");
		}

#undef CreateSemaphore

		void createSyncObjects()
		{
			const size_t framesInFlight = Swapchain::MAX_FRAMES_IN_FLIGHT;
			const size_t imageCount = _swapchain.ImageCount();

			m_renderFinishedSemaphores.resize(imageCount);

			for (size_t i = 0; i < framesInFlight; i++)
			{
				m_imageAvailableSemaphores[i] = CreateSemaphore(_device, _allocator);
				m_InFlightFences[i] = CreateFence(_device, _allocator, VK_FENCE_CREATE_SIGNALED_BIT);
			}

			for (size_t i = 0; i < imageCount; i++)
			{
				m_renderFinishedSemaphores[i] = CreateSemaphore(_device, _allocator);
			}
		}

		void createDescriptorSetLayout()
		{
			std::vector<VkDescriptorSetLayoutBinding> vkBindings
			{
				VkDescriptorSetLayoutBinding{ 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT },
				VkDescriptorSetLayoutBinding{ 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT }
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

		void copyBufferToImage(VkBuffer buffer, VkImage image, uint32_t width, uint32_t height)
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
			///////////////////////////////////////////////
				{
					VkBufferImageCopy region{};
					region.bufferOffset = 0;
					region.bufferRowLength = 0;
					region.bufferImageHeight = 0;
					region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
					region.imageSubresource.mipLevel = 0;
					region.imageSubresource.baseArrayLayer = 0;
					region.imageSubresource.layerCount = 1;
					region.imageOffset = { 0, 0, 0 };
					region.imageExtent = { width, height, 1 };

					vkCmdCopyBufferToImage(commandBuffer, buffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
				}
			///////////////////////////////////////////////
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

		void transitionImageLayout(VkImage image, VkFormat format, VkImageLayout oldLayout, VkImageLayout newLayout)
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
			///////////////////////////////////////////////

			VkImageMemoryBarrier barrier{};
			barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
			barrier.oldLayout = oldLayout;
			barrier.newLayout = newLayout;
			barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barrier.image = image;
			barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			barrier.subresourceRange.baseMipLevel = 0;
			barrier.subresourceRange.levelCount = 1;
			barrier.subresourceRange.baseArrayLayer = 0;
			barrier.subresourceRange.layerCount = 1;

			VkPipelineStageFlags sourceStage;
			VkPipelineStageFlags destinationStage;

			if (oldLayout == VK_IMAGE_LAYOUT_UNDEFINED && newLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL)
			{
				barrier.srcAccessMask = 0;
				barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
				sourceStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
				destinationStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
			}
			else if (oldLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL && newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
			{
				barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
				barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
				sourceStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
				destinationStage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
			}
			else
				throw std::runtime_error("Unsupported layout transition");

			vkCmdPipelineBarrier(commandBuffer, sourceStage, destinationStage, 0, 0, nullptr, 0, nullptr, 1, &barrier);

			///////////////////////////////////////////////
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

		void createTextureImage()
		{
			int texWidth{}, texHeight{};
			std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
				stbi_load("Textures/wood.jpg", &texWidth, &texHeight, nullptr, STBI_rgb_alpha), stbi_image_free);
			if (!pixels)
				throw std::runtime_error("Failed to load Textures/wood.jpg");

			const VkDeviceSize imageSize = VkDeviceSize(texWidth) * texHeight * STBI_rgb_alpha;
			VkBuffer stagingBuffer;
			VkDeviceMemory stagingBufferMemory;
			createBuffer(imageSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, stagingBuffer, stagingBufferMemory);

			void* data;
			vkMapMemory(_device, stagingBufferMemory, 0, imageSize, 0, &data);
			memcpy(data, pixels.get(), static_cast<size_t>(imageSize));
			vkUnmapMemory(_device, stagingBufferMemory);

			pixels.reset();

			CreateImage(_device, _allocator, _deviceMemoryProperties, texWidth, texHeight, VK_FORMAT_R8G8B8A8_SRGB, VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, m_textureImage, m_textureImageMemory);

			transitionImageLayout(m_textureImage, VK_FORMAT_R8G8B8A8_SRGB, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
			copyBufferToImage(stagingBuffer, m_textureImage, static_cast<uint32_t>(texWidth), static_cast<uint32_t>(texHeight));
			transitionImageLayout(m_textureImage, VK_FORMAT_R8G8B8A8_SRGB, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

			vkDestroyBuffer(_device, stagingBuffer, nullptr);
			vkFreeMemory(_device, stagingBufferMemory, nullptr);
		}

		void createTextureImageView()
		{
			m_textureImageView = CreateImageView(
				_device, 
				_allocator, 
				m_textureImage, 
				VK_FORMAT_R8G8B8A8_SRGB, 
				Render::ImageAspect::Color);
		}

		void createTextureSampler()
		{
			_textureSampler = CreateSampler(
				_device,
				_allocator,
				Render::Filter::Linear,
				Render::Filter::Linear,
				Render::AddressMode::Repeat,
				properties.limits.maxSamplerAnisotropy,
				0.0f,
				0.0f);
		}

		void createDescriptorPool()
		{
			std::vector<VkDescriptorPoolSize> poolSizes
			{
				{ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, static_cast<uint32_t>(Vulkan::Swapchain::MAX_FRAMES_IN_FLIGHT) },
				{ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, static_cast<uint32_t>(Vulkan::Swapchain::MAX_FRAMES_IN_FLIGHT) }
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

				VkDescriptorImageInfo imageInfo{};
				imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
				imageInfo.imageView = m_textureImageView;
				imageInfo.sampler = _textureSampler;

				std::array<VkWriteDescriptorSet, 2> descriptorWrites{};
				descriptorWrites[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
				descriptorWrites[0].dstSet = m_descriptorSets[i];
				descriptorWrites[0].dstBinding = 0;// uniform buffer binding index
				descriptorWrites[0].dstArrayElement = 0; // first item in array (ubo) to update
				descriptorWrites[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
				descriptorWrites[0].descriptorCount = 1;
				descriptorWrites[0].pBufferInfo = &bufferInfo;
				descriptorWrites[0].pImageInfo = nullptr;
				descriptorWrites[0].pTexelBufferView = nullptr;

				descriptorWrites[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
				descriptorWrites[1].dstSet = m_descriptorSets[i];
				descriptorWrites[1].dstBinding = 1;// uniform buffer binding index
				descriptorWrites[1].dstArrayElement = 0; // first item in array (ubo) to update
				descriptorWrites[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
				descriptorWrites[1].descriptorCount = 1;
				descriptorWrites[1].pBufferInfo = nullptr;
				descriptorWrites[1].pImageInfo = &imageInfo; 
				descriptorWrites[1].pTexelBufferView = nullptr;

				vkUpdateDescriptorSets(_device, static_cast<uint32_t>(descriptorWrites.size()), descriptorWrites.data(), 0, nullptr);
			}
		}

		VkRenderPass _renderPass{};
		VkPipelineLayout _pipelineLayout{};
		VkPipeline _pipeline{};

		// Это нужно только для RenderPass?...
		std::vector<VkFramebuffer> _swapChainFramebuffers;

		// TODO : store it in Swapchain?..

		VkCommandPool _commandPool{};
		std::vector<VkCommandBuffer> _commandBuffers;

		VkBuffer _vertexBuffer;
		VkDeviceMemory _vertexBufferMemory;

		VkBuffer _indexBuffer;
		VkDeviceMemory _indexBufferMemory;

		std::array<VkSemaphore, Swapchain::MAX_FRAMES_IN_FLIGHT> m_imageAvailableSemaphores;
		std::vector<VkSemaphore> m_renderFinishedSemaphores;
		std::array<VkFence, Swapchain::MAX_FRAMES_IN_FLIGHT> m_InFlightFences;
		uint32_t m_currentFrame;

		VkDescriptorSetLayout _descriptorSetLayout;

		std::vector<VkBuffer> uniformBuffers;
		std::vector<VkDeviceMemory> uniformBuffersMemory;
		std::vector<void*> m_uniformBuffersMapped;

		VkDescriptorPool _descriptorPool;
		std::vector<VkDescriptorSet> m_descriptorSets;

		VkImage m_textureImage;
		VkDeviceMemory m_textureImageMemory;
		VkImageView m_textureImageView;
		VkSampler _textureSampler;
	};
} // namespace Eugenix::Vulkan
