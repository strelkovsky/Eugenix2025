#pragma once

#include <fstream>

#include "Engine/IO/IO.h"

#include "App/SandboxApp.h"
#include "Render/Vertex.h"
#include "Render/Vulkan/Pipeline.h"
#include "Render/Vulkan/RenderPass.h"
#include "Render/Vulkan/Synchroniztion.h"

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
	class TriangleRendererApp final : public SandboxApp
	{
	public:
		TriangleRendererApp() : SandboxApp(CreateDraftTriangleConfig())
		{
		}

	protected:
		bool onInit() override
		{
			createRenderPass();
			createPipelineLayout();
			createPipeline();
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

			vkDestroyRenderPass(_device, _renderPass, _allocator);

			vkDestroyPipelineLayout(_device, _pipelineLayout, _allocator);
			vkDestroyPipeline(_device, _pipeline, _allocator);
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
		void recreateSwapchain()
		{
			printf("recreate");
		}

		void recordCommandBuffers(VkCommandBuffer cmdBuffer, uint32_t imageIndex)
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
					{ vertShaderModule, VK_SHADER_STAGE_VERTEX_BIT,   "main" },
					{ fragShaderModule, VK_SHADER_STAGE_FRAGMENT_BIT, "main" },
				},
				bindings,
				attributes,
				VK_FRONT_FACE_CLOCKWISE,
				_pipelineLayout,
				VK_NULL_HANDLE,
				renderingInfo
				);

			vkDestroyShaderModule(_device, vertShaderModule, _allocator);
			vkDestroyShaderModule(_device, fragShaderModule, _allocator);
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

		// TODO : store it in Swapchain?..

		VkCommandPool _commandPool{};
		std::vector<VkCommandBuffer> _commandBuffers;

		VkBuffer _vertexBuffer;
		VkDeviceMemory _vertexBufferMemory;

		std::array<VkSemaphore, Swapchain::MAX_FRAMES_IN_FLIGHT> m_imageAvailableSemaphores;
		std::vector<VkSemaphore> m_renderFinishedSemaphores;
		std::array<VkFence, Swapchain::MAX_FRAMES_IN_FLIGHT> m_InFlightFences;
		uint32_t m_currentFrame;
	};
} // namespace Eugenix::Vulkan
