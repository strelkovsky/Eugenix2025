#pragma once

#include <deque>
#include <fstream>

#include <glm/gtc/matrix_transform.hpp>

#include <memory>
#include <optional>
#include "Render/Vulkan/ImageData.h"


#include "LegacySampleApp.h"
#include "Render/Vulkan/Texture.h"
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
			EX_TRY(createTextureSampler());

			EX_TRY(createUniformBuffers());
			EX_TRY(createDescriptorPool());
			EX_TRY(createDescriptorSets());
			return {};
		}

		void destroySample() override
		{
			vkDestroyDescriptorPool(_vk.device, _descriptorPool, _vk.allocator);

			_uniformBuffers.clear();
			vkDestroyDescriptorSetLayout(_vk.device, _descriptorSetLayout, _vk.allocator);
			_texture.reset();
			vkDestroySampler(_vk.device, _textureSampler, _vk.allocator);
		}

	private:
		Result<> updateFrame(uint32_t frameIndex) override
		{
			const float time = animationTime();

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
			bindIndexBuffer(cmdBuffer, _indexBuffer, 0, VK_INDEX_TYPE_UINT16);
			vkCmdBindDescriptorSets(cmdBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, _pipelineLayout, 0, 1, &m_descriptorSets[_frameIndex], 0, nullptr);
			_passes.calls.buffer(_uniformBuffers[_frameIndex].handle(), DrawTrace::Access::Input, 0);
			_passes.calls.image(_texture->handle(), DrawTrace::Access::Input, 0, 0, 1);
			_stats.bindSet(1, 1);

			issueIndexed(cmdBuffer, static_cast<uint32_t>(Render::quad_indices.size()), 1, 0, 0, 0);
			_stats.draw(static_cast<uint32_t>(Render::quad_indices.size()));
			_ui.draw(cmdBuffer);
			vkCmdEndRenderPass(cmdBuffer);

			return {};
		}

		Result<> createPipelineLayout()
		{
			EX_ASSIGN(_pipelineLayout, CreatePipelineLayout(_vk.device, _vk.allocator, { _descriptorSetLayout }));
			return {};
		}

		Result<> createPipeline(VkPipeline& pipeline, const fs::path& directory) override
		{
			ShaderModule vertShaderModule, fragShaderModule;
			EX_TRY(vertShaderModule.load(_vk.device, _vk.allocator, _reload.shaderPath("UBO/main_ubo_textured.vert", directory)));
			EX_TRY(fragShaderModule.load(_vk.device, _vk.allocator, _reload.shaderPath("UBO/main_ubo_textured.frag", directory)));

			std::vector bindings = { Render::VertexUV::getBindingDescription() };
			std::vector attributes = { Render::VertexUV::getAttributeDescriptions() };

			EX_ASSIGN(pipeline, CreatePipeline(
				_pipelineCache,
				{
					{ vertShaderModule, VK_SHADER_STAGE_VERTEX_BIT,   "main" },
					{ fragShaderModule, VK_SHADER_STAGE_FRAGMENT_BIT, "main" },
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
			EX_TRY(checkResult(vkCreateDescriptorSetLayout(_vk.device, &layoutInfo, _vk.allocator, &layout), "vkCreateDescriptorSetLayout"));
			_pipelineCache.catalog.base.addSet(0, layoutInfo);
			_descriptorSetLayout = layout;
			return {};
		}

		Result<> createUniformBuffers()
		{
			for (size_t i = 0; i < frameCount(); ++i)
			{
				EX_TRY(_uniformBuffers.emplace_back().init(_vk.device, _vk.memory,
					sizeof(UniformBufferObject), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT));
			}
			return {};
		}

		Result<> createTextureImage()
		{
			ImageData image;
			EX_ASSIGN(image, loadRgba("Textures/wood.jpg"));
			EX_TRY(_texture.emplace().init(_vk.device, _vk.memory,
				VkExtent2D{uint32_t(image.width), uint32_t(image.height)},
				VK_FORMAT_R8G8B8A8_SRGB, 1, VK_SAMPLE_COUNT_1_BIT, 1, BarrierMode::Core));
			return queueUpload(&*_texture, image.pixels.get(), image.size());
		}

		Result<> createTextureSampler()
		{
			EX_ASSIGN(_textureSampler, CreateSampler(
				_vk.device,
				_vk.allocator,
				Render::Filter::Linear,
				Render::Filter::Linear,
				Render::AddressMode::Repeat,
				_vk.properties.limits.maxSamplerAnisotropy,
				0.0f,
				0.0f));
			return {};
		}

		Result<> createDescriptorPool()
		{
			std::vector<VkDescriptorPoolSize> poolSizes
			{
				{ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, frameCount() },
				{ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, frameCount() }
			};

			VkDescriptorPoolCreateInfo poolInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
			poolInfo.poolSizeCount = static_cast<uint32_t>(poolSizes.size());
			poolInfo.pPoolSizes = poolSizes.data();
			poolInfo.maxSets = frameCount();
			poolInfo.flags = 0;

			VkDescriptorPool pool{};
			EX_TRY(checkResult(vkCreateDescriptorPool(_vk.device, &poolInfo, _vk.allocator, &pool), "vkCreateDescriptorPool"));
			_descriptorPool = pool;
			return {};
		}

		Result<> createDescriptorSets()
		{
			std::vector<VkDescriptorSetLayout> layouts(frameCount(), _descriptorSetLayout);
			VkDescriptorSetAllocateInfo allocInfo{};
			allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
			allocInfo.descriptorPool = _descriptorPool;
			allocInfo.descriptorSetCount = frameCount();
			allocInfo.pSetLayouts = layouts.data();

			m_descriptorSets.resize(frameCount());
			EX_TRY(checkResult(vkAllocateDescriptorSets(_vk.device, &allocInfo, m_descriptorSets.data()), "vkAllocateDescriptorSets"));

			for (size_t i = 0; i < frameCount(); i++)
			{
				const auto bufferInfo = _uniformBuffers[i].descriptor();

				VkDescriptorImageInfo imageInfo{};
				imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
				imageInfo.imageView = _texture->view;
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

				vkUpdateDescriptorSets(_vk.device, static_cast<uint32_t>(descriptorWrites.size()), descriptorWrites.data(), 0, nullptr);
			}
			return {};
		}

		void resources(ResourceCatalog& list) override
		{
			LegacySampleApp::resources(list);
			list.add("Frame uniforms", &_uniformBuffers[_frameIndex]);
			list.add("Wood", &*_texture);
		}

		VkBuffer _vertexBuffer{};
		VkBuffer _indexBuffer{};

		VkDescriptorSetLayout _descriptorSetLayout{};

		std::deque<Buffer> _uniformBuffers;
		VkDescriptorPool _descriptorPool{};
		std::vector<VkDescriptorSet> m_descriptorSets;

		std::optional<Texture> _texture;
		VkSampler _textureSampler{};
	};
} // namespace Eugenix::Vulkan
