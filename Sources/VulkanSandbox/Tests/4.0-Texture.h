#pragma once

#include <deque>
#include <fstream>

#include <glm/gtc/matrix_transform.hpp>

#include <memory>
#include <stb_image.h>


#include "LegacySampleApp.h"
#include "Render/Vertex.h"
#include "Render/Vulkan/Pipeline.h"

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
	class TexturedApp final : public LegacySampleApp
	{
	public:
		TexturedApp() : LegacySampleApp(CreateConfig2())
		{
		}
	protected:
		Result<> prepareSample() override
		{
			EX_TRY(createDescriptorSetLayout());
			EX_TRY(createPipelineLayout());
			EX_ASSIGN(_vertexBuffer, uploadGeometry(Render::quad_vertices_uv, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT));
			EX_ASSIGN(_indexBuffer, uploadGeometry(Render::quad_indices, VK_BUFFER_USAGE_INDEX_BUFFER_BIT));

			EX_TRY(createTextureImage());
			EX_TRY(createTextureImageView());
			EX_TRY(createTextureSampler());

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
			vkDestroyImageView(_device, m_textureImageView, _allocator);
			vkDestroyImage(_device, m_textureImage, _allocator);
			vkFreeMemory(_device, m_textureImageMemory, _allocator);
			vkDestroySampler(_device, _textureSampler, _allocator);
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
			EX_TRY(vertShaderModule.load(_device, _allocator, "Shaders/Vulkan/UBO/main_ubo_textured.vert.spv"));
			EX_TRY(fragShaderModule.load(_device, _allocator, "Shaders/Vulkan/UBO/main_ubo_textured.frag.spv"));

			std::vector bindings = { Render::VertexUV::getBindingDescription() };
			std::vector attributes = { Render::VertexUV::getAttributeDescriptions() };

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
				VkDescriptorSetLayoutBinding{ 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT },
				VkDescriptorSetLayoutBinding{ 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT }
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

		Result<> transitionImageLayout(VkCommandBuffer commandBuffer, VkImageLayout oldLayout, VkImageLayout newLayout)
		{
			VkImageMemoryBarrier barrier{};
			barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
			barrier.oldLayout = oldLayout;
			barrier.newLayout = newLayout;
			barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barrier.image = m_textureImage;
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
				return fail(ErrorKind::Asset, "Unsupported layout transition");

			vkCmdPipelineBarrier(commandBuffer, sourceStage, destinationStage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
			return {};
		}

		Result<> createTextureImage()
		{
			int texWidth{}, texHeight{};
			std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
				stbi_load("Textures/wood.jpg", &texWidth, &texHeight, nullptr, STBI_rgb_alpha), stbi_image_free);
			if (!pixels)
				return fail(ErrorKind::Asset, "Failed to load Textures/wood.jpg");

			const VkDeviceSize imageSize = VkDeviceSize(texWidth) * texHeight * STBI_rgb_alpha;
			Tutorial::Buffer staging;
			EX_TRY(staging.init(_device, _deviceMemoryProperties, imageSize,
				VK_BUFFER_USAGE_TRANSFER_SRC_BIT, pixels.get()));
			pixels.reset();

			EX_TRY(CreateImage(_device, _allocator, _deviceMemoryProperties, texWidth, texHeight,
				VK_FORMAT_R8G8B8A8_SRGB, VK_IMAGE_TILING_OPTIMAL,
				VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
				VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, m_textureImage, m_textureImageMemory));

			EX_TRY(submitUpload([&](VkCommandBuffer cmd) -> Result<>
			{
				EX_TRY(transitionImageLayout(cmd, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL));

				VkBufferImageCopy region{};
				region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
				region.imageSubresource.layerCount = 1;
				region.imageExtent = { uint32_t(texWidth), uint32_t(texHeight), 1 };
				vkCmdCopyBufferToImage(cmd, staging.handle(), m_textureImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

				EX_TRY(transitionImageLayout(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL));
				return {};
			}));
			return {};
		}

		Result<> createTextureImageView()
		{
			EX_ASSIGN(m_textureImageView, CreateImageView(
				_device, 
				_allocator, 
				m_textureImage, 
				VK_FORMAT_R8G8B8A8_SRGB, 
				Render::ImageAspect::Color));
			return {};
		}

		Result<> createTextureSampler()
		{
			EX_ASSIGN(_textureSampler, CreateSampler(
				_device,
				_allocator,
				Render::Filter::Linear,
				Render::Filter::Linear,
				Render::AddressMode::Repeat,
				properties.limits.maxSamplerAnisotropy,
				0.0f,
				0.0f));
			return {};
		}

		Result<> createDescriptorPool()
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
			return {};
		}

		VkBuffer _vertexBuffer{};
		VkBuffer _indexBuffer{};

		VkDescriptorSetLayout _descriptorSetLayout{};

		std::deque<Tutorial::Buffer> _uniformBuffers;
		VkDescriptorPool _descriptorPool{};
		std::vector<VkDescriptorSet> m_descriptorSets;

		VkImage m_textureImage{};
		VkDeviceMemory m_textureImageMemory{};
		VkImageView m_textureImageView{};
		VkSampler _textureSampler{};
	};
} // namespace Eugenix::Vulkan
