#pragma once

#include <fstream>

#include "Engine/IO/IO.h"

#include "App/SandboxApp.h"
#include "Render/Vertex.h"
#include "Render/Vulkan/Pipeline.h"
#include "Render/Vulkan/RenderPass.h"
#include "Render/Vulkan/Synchroniztion.h"

namespace Eugenix::Vulkan
{
	class TriangleApp final : public SandboxApp
	{
	protected:
		bool onInit() override
		{
			createRenderPass();
			createPipelineLayout();
			createPipeline();
			createFramebuffers();
			createCommandPool();
			createVertexBuffer();
			createCommandBuffers();
			createSyncObjects(); // TODO : store in Swapchain?..

			m_currentFrame = 0;

			return true;
		}

		void onCleanup() override
		{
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

			vkDestroyCommandPool(_device, _commandPool, _allocator);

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
			//printf("DT : %f\n", deltaTime);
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
			vkCmdDraw(cmdBuffer, static_cast<uint32_t>(Render::triangleVertices.size()), 1, 0, 0);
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
			_pipelineLayout = CreatePipelineLayout(_device, _allocator);
		}

		void createPipeline()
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

		std::array<VkSemaphore, Swapchain::MAX_FRAMES_IN_FLIGHT> m_imageAvailableSemaphores;
		std::vector<VkSemaphore> m_renderFinishedSemaphores;
		// фенсы предназначены для создания зависимостей между очередью и хостом.
		std::array<VkFence, Swapchain::MAX_FRAMES_IN_FLIGHT> m_InFlightFences;
		uint32_t m_currentFrame;
	};
} // namespace Eugenix::Vulkan
