#include "../LegacySampleApp.h"

#include <chrono>
#include <format>

namespace Eugenix::Vulkan
{
	float LegacySampleApp::animationTime() const
	{
		if (_fixedStep > 0)
			return _fixedStep * _animationFrame;
		return std::chrono::duration<float>(std::chrono::steady_clock::now() - _animationStart).count();
	}

	void LegacySampleApp::resources(ResourceCatalog& list)
	{
		for (auto& buffer : _geometry)
			list.add(std::format("{} geometry", ResourceCatalog::type(buffer)), &buffer);
	}

	Result<> LegacySampleApp::initializeResources()
	{
		return prepareSample();
	}

	Result<> LegacySampleApp::createPresentation(bool formatChanged)
	{
		if (formatChanged)
		{
			destroyFormatResources();
			EX_TRY(createFormatResources());
		}
		EX_TRY(createImageResources());
		EX_TRY(attachUi(_renderPass));
		onUiAttached();
		return {};
	}

	Result<> LegacySampleApp::createFormatResources()
	{
		if (!_config.vulkan.enableDynamicRendering)
			EX_ASSIGN(_renderPass, DefaultRenderPass(_device, _allocator, _swapchain.ImageFormat()));

		EX_TRY(createPipeline(_pipeline, _reload.directory()));
		_debug.name(VK_OBJECT_TYPE_PIPELINE, _pipeline, _config.window.title.c_str());
		_debug.name(VK_OBJECT_TYPE_RENDER_PASS, _renderPass, "Main render pass");
		return {};
	}

	Result<size_t> LegacySampleApp::applyShaders(const fs::path& directory, const std::set<std::string>& changed)
	{
		if (!_pipeline || changed.empty())
			return 0;

		VkPipeline replacement{};
		EX_TRY(createPipeline(replacement, directory));
		auto ready = waitForFrames();
		if (ready)
		{
			std::swap(_pipeline, replacement);
			_debug.name(VK_OBJECT_TYPE_PIPELINE, _pipeline, _config.window.title.c_str());
		}
		_pipelineCache.release(replacement);
		EX_TRY(ready);
		return 1;
	}

	void LegacySampleApp::destroyFormatResources()
	{
		_pipelineCache.release(_pipeline);
		vkDestroyRenderPass(_device, _renderPass, _allocator);
		_pipeline = VK_NULL_HANDLE;
		_renderPass = VK_NULL_HANDLE;
	}

	Result<> LegacySampleApp::createImageResources()
	{
		if (_config.vulkan.enableDynamicRendering)
			return {};

		_swapChainFramebuffers.resize(_swapchain.ImageCount());
		VkFramebufferCreateInfo info{ VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
		info.renderPass = _renderPass;
		info.attachmentCount = 1;
		info.width = _swapchain.Extent().width;
		info.height = _swapchain.Extent().height;
		info.layers = 1;

		for (size_t i = 0; i < _swapChainFramebuffers.size(); ++i)
		{
			info.pAttachments = &_swapchain.ImageViews()[i];
			VkFramebuffer framebuffer{};
			EX_TRY(checkResult(vkCreateFramebuffer(_device, &info, _allocator, &framebuffer), "vkCreateFramebuffer"));
			_swapChainFramebuffers[i] = framebuffer;
		}
		return {};
	}

	void LegacySampleApp::releasePresentation()
	{
		for (auto framebuffer : _swapChainFramebuffers)
			vkDestroyFramebuffer(_device, framebuffer, _allocator);
		_swapChainFramebuffers.clear();
	}

	Result<> LegacySampleApp::recordFrame(const FrameContext& frame, uint32_t imageIndex)
	{
		EX_TRY(updateUi());
		if (!_animationFrame)
			_animationStart = std::chrono::steady_clock::now();
		EX_TRY(updateFrame(_frameIndex));
		++_animationFrame;
		// Legacy samples draw ImGui inside their single render pass.
		if (_passes.recording())
		{
			_passes.begin(frame.commands, _stats.drawCalls, _config.window.title);
			_passes.backbuffer();
			ResourceCatalog list;
			resources(list);
			for (const auto& entry : list.entries)
				if (entry.image)
					_passes.image(entry.image, PassInspector::Access::Input);
				else
					_passes.buffer(entry.buffer->handle());
		}
		EX_TRY(recordCommandBuffers(frame.commands, imageIndex));
		_passes.end(frame.commands, _stats.drawCalls);
		inspectFrame(frame.commands);
		return {};
	}

	void LegacySampleApp::releaseResources()
	{
		destroyFormatResources();
		vkDestroyPipelineLayout(_device, _pipelineLayout, _allocator);
		destroySample();

		_geometry.clear();
	}
} // namespace Eugenix::Vulkan
