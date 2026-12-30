#include "SandboxApp.h"

#include "Engine/Core/Log.h"
#include <utility>

namespace Eugenix::Vulkan
{
	SandboxApp::SandboxApp(const AppConfig& config)
		: _config(config)
	{
	}

	int SandboxApp::Run(std::string_view sample)
	{
		_runStart = std::chrono::steady_clock::now();
		auto status = initRuntime();
		bool cleanup = false;
		if (status && !_window.ShouldClose())
		{
			status = onInit();
			cleanup = status || _config.vulkan.cleanupPartialInit;
		}
		if (status)
			status = runLoop();

		shutdown(cleanup, status, sample.empty() ? std::string_view(_config.window.title) : sample);
		if (!status)
		{
			const auto& error = status.error();
			if (error.result == VK_SUCCESS)
				LogError("{}", error.message);
			else
				LogError("{} failed, VkResult = {}", error.message, int(error.result));
			return EXIT_FAILURE;
		}
		return EXIT_SUCCESS;
	}

	Result<> SandboxApp::initRuntime()
	{
		DeviceDiagnostics diagnostics{};
		EX_ASSIGN(diagnostics, VulkanDeviceContext::diagnosticsFromEnvironment());
		if (!_window.Init(_config.window))
			return fail(ErrorKind::Initialization, "Window initialization failed");

		EX_TRY(_context.initialize(_window, _config.vulkan, diagnostics));
		EX_TRY(_pipelineCache.init(_vk.device, _vk.properties, _vk.enabled.pipelineFeedback, _vk.allocator));
		return _presentation.initialize(_vk, _window, _config.window.automated);
	}

	Result<> SandboxApp::runLoop()
	{
		auto previousTime = std::chrono::steady_clock::now();
		while (!_window.ShouldClose())
		{
			_window.Update();
			bool ready{};
			EX_ASSIGN(ready, _presentation.prepare());
			if (!ready)
			{
				// Exclude time spent minimized or rebuilding from the next simulation step.
				previousTime = std::chrono::steady_clock::now();
				continue;
			}

			const auto currentTime = std::chrono::steady_clock::now();
			auto deltaTime = std::chrono::duration<float>(currentTime - previousTime).count();
			previousTime = currentTime;

			onUpdate(_fixedStep > 0 ? _fixedStep : deltaTime);
			EX_TRY(onRender());

			if (_config.vulkan.waitIdlePerFrame)
				EX_TRY(checkResult(vkDeviceWaitIdle(_vk.device), "vkDeviceWaitIdle"));
		}
		return {};
	}

	void SandboxApp::shutdown(bool clientStarted, Result<>& status, std::string_view sample)
	{
		if (_vk.device)
		{
			const bool idle = _context.waitForShutdown(status, sample);
			if (clientStarted)
			{
				auto cleanup = onCleanup(idle);
				if (status && !cleanup)
					status = std::move(cleanup);
			}
			_pipelineCache.destroy(idle && clientStarted);
			_presentation.shutdown();
		}
		_context.destroy();
		if (_window.GetGLFWWindow())
			_window.Shutdown();
	}
} // namespace Eugenix::Vulkan
