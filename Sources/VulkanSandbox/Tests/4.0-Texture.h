#pragma once

#include <fstream>

#include <glm/gtc/matrix_transform.hpp>

#include <memory>
#include <optional>
#include "Render/Vulkan/ImageData.h"
#include "Render/Vulkan/Resources.h"

#include "LegacySampleApp.h"
#include "Render/Vulkan/DescriptorSets.h"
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
		Status prepareSample() override
		{
			EX_ASSIGN(_vertexBuffer, uploadGeometry(Render::quad_vertices_uv, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT));
			EX_ASSIGN(_indexBuffer, uploadGeometry(Render::quad_indices, VK_BUFFER_USAGE_INDEX_BUFFER_BIT));

			EX_TRY(createTextureImage());
			EX_TRY(createTextureSampler());

			EX_TRY(_uniforms.init(_vk, frameCount(), sizeof(UniformBufferObject), _pipelineCache.catalog.base,
				{ _textureSampler, _texture->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL }));
			return createPipelineLayout();
		}

		void destroySample() override
		{
			_uniforms.reset();
			_texture.reset();
			vkDestroySampler(_vk.device, _textureSampler, _vk.allocator);
		}

	private:
		Status updateFrame(uint32_t frameIndex) override
		{
			const float time = animationTime();

			UniformBufferObject ubo{};
			ubo.model = glm::rotate(glm::mat4(1.0f), time * glm::radians(90.0f), glm::vec3(0.0f, 0.0f, 1.0f));
			ubo.view = glm::lookAt(glm::vec3(2.0f), glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, 1.0f));
			ubo.proj = glm::perspective(glm::radians(45.0f), _swapchain.Extent().width / (float)_swapchain.Extent().height, 0.1f, 10.0f);
			ubo.proj[1][1] *= -1.0f;

			EX_TRY(_uniforms.buffer(frameIndex).write(&ubo, sizeof(ubo)));
			return {};
		}

		Status recordCommandBuffers(VkCommandBuffer cmdBuffer, uint32_t imageIndex) override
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

			bindSamplePipeline(cmdBuffer);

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
			_uniforms.bind(cmdBuffer, _pipelineLayout, _frameIndex);
			_passes.calls.buffer(_uniforms.buffer(_frameIndex).handle(), DrawTrace::Access::Input, 0);
			_passes.calls.image(_texture->handle(), DrawTrace::Access::Input, 0, 0, 1);
			_stats.bindSet(1, 1);

			issueIndexed(cmdBuffer, static_cast<uint32_t>(Render::quad_indices.size()), 1, 0, 0, 0);
			_stats.draw(static_cast<uint32_t>(Render::quad_indices.size()));
			_ui.draw(cmdBuffer);
			vkCmdEndRenderPass(cmdBuffer);

			return {};
		}

		Status createPipelineLayout()
		{
			EX_ASSIGN(_pipelineLayout, CreatePipelineLayout(_vk.device, _vk.allocator, { _uniforms.layout() }));
			return {};
		}

		Status createPipeline() override
		{
			return createVertexPipeline<Render::VertexUV>(
				"UBO/main_ubo_textured.vert", "UBO/main_ubo_textured.frag", VK_FRONT_FACE_COUNTER_CLOCKWISE);
		}

		Status createTextureImage()
		{
			ImageData image;
			EX_ASSIGN(image, loadRgba("Textures/wood.jpg"));
			EX_TRY(_texture.emplace().init(_vk,
				VkExtent2D{uint32_t(image.width), uint32_t(image.height)},
				VK_FORMAT_R8G8B8A8_SRGB, 1, VK_SAMPLE_COUNT_1_BIT, 1, BarrierMode::Core));
			return queueUpload(&*_texture, image.pixels.get(), image.size());
		}

		Status createTextureSampler()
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

		void resources(ResourceCatalog& list) override
		{
			LegacySampleApp::resources(list);
			list.add("Frame uniforms", &_uniforms.buffer(_frameIndex));
			list.add("Wood", &*_texture);
		}

		VkBuffer _vertexBuffer{};
		VkBuffer _indexBuffer{};

		UniformBindings _uniforms;

		std::optional<Texture> _texture;
		VkSampler _textureSampler{};
	};
} // namespace Eugenix::Vulkan
