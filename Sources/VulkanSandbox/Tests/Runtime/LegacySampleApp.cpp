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

	Status LegacySampleApp::initializeResources()
	{
		return prepareSample();
	}

	Status LegacySampleApp::createPresentation(bool formatChanged)
	{
		if (formatChanged)
		{
			_pipelines.clear();
			_pipeline = nullptr;
		}
		EX_TRY(_target.attach(_vk, _swapchain));
		if (formatChanged)
		{
			EX_TRY(createPipeline());
			_debug.name(VK_OBJECT_TYPE_RENDER_PASS, _target.renderPass(), "Main render pass");
		}
		EX_TRY(attachUi(_target.renderPass()));
		onUiAttached();
		return {};
	}

	void LegacySampleApp::releasePresentation()
	{
		_target.detach();
	}

	Status LegacySampleApp::recordFrame(const FrameContext& frame)
	{
		EX_TRY(updateUi(frame));
		if (!_animationFrame)
			_animationStart = std::chrono::steady_clock::now();
		EX_TRY(updateFrame(frame.slot));
		++_animationFrame;
		// Legacy samples draw ImGui inside their single render pass.
		EX_TRY(_passes.record(frame.commands, _stats.drawCalls, _config.window.title, [&]() -> Status
		{
			if (_passes.recording())
			{
				_passes.backbuffer();
				ResourceCatalog list;
				resources(list);
				for (const auto& entry : list.entries)
					if (entry.image)
						_passes.image(entry.image, PassInspector::Access::Input);
					else
						_passes.buffer(entry.buffer->handle());
			}
			EX_TRY(_target.begin(frame.commands, frame.imageIndex, clearColor()));
			++_stats.passes;
			if (_pipeline)
				_encoder.bindGraphics(*_pipeline, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
			recordDraws(_encoder);
			_ui.draw(frame.commands);
			return _target.end();
		}));
		EX_TRY(inspectFrame(frame.commands));
		return {};
	}

	void LegacySampleApp::releaseResources()
	{
		_pipelines.clear();
		_pipeline = nullptr;
		_target.reset();
		vkDestroyPipelineLayout(_vk.device, _pipelineLayout, _vk.allocator);
		destroySample();

		_geometry.clear();
	}
} // namespace Eugenix::Vulkan
