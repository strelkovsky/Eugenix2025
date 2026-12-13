#pragma once

#include <deque>
#include <fstream>

#include <glm/gtc/matrix_transform.hpp>


#include "LegacySampleApp.h"
#include "Render/Vertex.h"
#include "Render/Vulkan/Pipeline.h"

namespace Eugenix::Vulkan
{
	class UBOApp final : public LegacySampleApp
	{
	protected:
		Result<> prepareSample() override
		{
			EX_TRY(createDescriptorSetLayout());
			EX_TRY(createPipelineLayout());
			EX_ASSIGN(_vertexBuffer, uploadGeometry(Render::quad_vertices, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT));
			EX_ASSIGN(_indexBuffer, uploadGeometry(Render::quad_indices, VK_BUFFER_USAGE_INDEX_BUFFER_BIT));

			EX_TRY(createUniformBuffers());
			EX_TRY(createDescriptorPool());
			EX_TRY(createDescriptorSets());
			return {};
		}

		void destroySample() override
		{
			vkDestroyDescriptorPool(_device, _descriptorPool, _allocator);

			_uniformBuffers.clear();
			vkDestroyDescriptorSetLayout(_device, _descriptorSetLayout, _allocator);
		}

	private:
		Result<> updateFrame(uint32_t frameIndex) override
		{
			static auto startTime = std::chrono::high_resolution_clock::now();

			auto currentTime = std::chrono::high_resolution_clock::now();
			float time = std::chrono::duration<float, std::chrono::seconds::period>(currentTime - startTime).count();

			UniformBufferObject ubo{};
			ubo.model = glm::rotate(glm::mat4(1.0f), time * glm::radians(90.0f), glm::vec3(0.0f, 0.0f, 1.0f));
			ubo.view = glm::lookAt(glm::vec3(2.0f), glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, 1.0f));
			ubo.proj = glm::perspective(glm::radians(45.0f), _swapchain.Extent().width / (float)_swapchain.Extent().height, 0.1f, 10.0f);
			ubo.proj[1][1] *= -1.0f;

			EX_TRY(_uniformBuffers[frameIndex].write(&ubo, sizeof(ubo)));
			return {};
		}

		Result<> recordCommandBuffers(VkCommandBuffer cmdBuffer, uint32_t imageIndex) override
		{
			VkCommandBufferBeginInfo beginInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
			beginInfo.pNext = nullptr;
			beginInfo.flags = 0;
			beginInfo.pInheritanceInfo = nullptr;

			EX_TRY(checkResult(vkBeginCommandBuffer(cmdBuffer, &beginInfo), "vkBeginCommandBuffer"));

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

			EX_TRY(checkResult(vkEndCommandBuffer(cmdBuffer), "vkEndCommandBuffer"));
			return {};
		}

		Result<> createPipelineLayout()
		{
			EX_ASSIGN(_pipelineLayout, CreatePipelineLayout(_device, _allocator, { _descriptorSetLayout }));
			return {};
		}

		Result<> createPipeline() override
		{
			ShaderModule vertShaderModule, fragShaderModule;
			EX_TRY(vertShaderModule.load(_device, _allocator, "Shaders/Vulkan/UBO/main_ubo.vert.spv"));
			EX_TRY(fragShaderModule.load(_device, _allocator, "Shaders/Vulkan/UBO/main_ubo.frag.spv"));

			std::vector bindings = { Render::Vertex::getBindingDescription() };
			std::vector attributes = { Render::Vertex::getAttributeDescriptions() };

			EX_ASSIGN(_pipeline, CreatePipeline(
				_device,
				_allocator,
				{
					{ vertShaderModule.Get(), VK_SHADER_STAGE_VERTEX_BIT,   "main" },
					{ fragShaderModule.Get(), VK_SHADER_STAGE_FRAGMENT_BIT, "main" },
				},
				bindings,
				attributes,
				VK_FRONT_FACE_COUNTER_CLOCKWISE,
				_pipelineLayout,
				_renderPass
				));
			return {};
		}

		Result<> createDescriptorSetLayout()
		{
			std::vector<VkDescriptorSetLayoutBinding> vkBindings
			{
				VkDescriptorSetLayoutBinding{ 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT }
			};

			VkDescriptorSetLayoutCreateInfo layoutInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
			layoutInfo.bindingCount = static_cast<uint32_t>(vkBindings.size());
			layoutInfo.pBindings = vkBindings.data();

			VkDescriptorSetLayout layout{};
			EX_TRY(checkResult(vkCreateDescriptorSetLayout(_device, &layoutInfo, _allocator, &layout), "vkCreateDescriptorSetLayout"));
			_descriptorSetLayout = layout;
			return {};
		}

		Result<> createUniformBuffers()
		{
			for (size_t i = 0; i < Swapchain::MAX_FRAMES_IN_FLIGHT; ++i)
			{
				EX_TRY(_uniformBuffers.emplace_back().init(_device, _deviceMemoryProperties,
					sizeof(UniformBufferObject), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT));
			}
			return {};
		}

		Result<> createDescriptorPool()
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

			VkDescriptorPool pool{};
			EX_TRY(checkResult(vkCreateDescriptorPool(_device, &poolInfo, _allocator, &pool), "vkCreateDescriptorPool"));
			_descriptorPool = pool;
			return {};
		}

		Result<> createDescriptorSets()
		{
			std::vector<VkDescriptorSetLayout> layouts(Swapchain::MAX_FRAMES_IN_FLIGHT, _descriptorSetLayout);
			VkDescriptorSetAllocateInfo allocInfo{};
			allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
			allocInfo.descriptorPool = _descriptorPool;
			allocInfo.descriptorSetCount = static_cast<uint32_t>(Swapchain::MAX_FRAMES_IN_FLIGHT);
			allocInfo.pSetLayouts = layouts.data();

			m_descriptorSets.resize(Vulkan::Swapchain::MAX_FRAMES_IN_FLIGHT);
			EX_TRY(checkResult(vkAllocateDescriptorSets(_device, &allocInfo, m_descriptorSets.data()), "vkAllocateDescriptorSets"));

			for (size_t i = 0; i < Vulkan::Swapchain::MAX_FRAMES_IN_FLIGHT; i++)
			{
				const auto bufferInfo = _uniformBuffers[i].descriptor();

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
			return {};
		}

		VkBuffer _vertexBuffer{};
		VkBuffer _indexBuffer{};

		VkDescriptorSetLayout _descriptorSetLayout{};

		std::deque<Tutorial::Buffer> _uniformBuffers;
		VkDescriptorPool _descriptorPool{};
		std::vector<VkDescriptorSet> m_descriptorSets;
	};
} // namespace Eugenix::Vulkan
