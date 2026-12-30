#include "SandboxApp.h"

#include "Render/Vulkan/Debug.h"
#include "Render/Vulkan/Environment.h"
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
		if (status)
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
		const auto mode = environmentVariable(L"EUGENIX_VK_DEVICE_FAULT");
		if (!mode.empty() && mode != L"off" && mode != L"on" && mode != L"checkpoints")
			return fail(ErrorKind::Initialization, "EUGENIX_VK_DEVICE_FAULT must be off, on or checkpoints");
		_diagnostics = mode != L"off";
		_checkpoints = mode == L"checkpoints";
		if (_diagnostics)
		{
			_faultDirectory = environmentVariable(L"EUGENIX_VK_DEVICE_FAULT_DIR");
			if (_faultDirectory.empty())
			{
				_faultDirectory = environmentVariable(L"LOCALAPPDATA");
				if (!_faultDirectory.empty())
					_faultDirectory /= L"Eugenix/VulkanSandbox/DeviceFaults";
			}
		}

		if (!_window.Init(_config.window))
			return fail(ErrorKind::Initialization, "Window initialization failed");
		if (!createInstance(_config.vulkan))
			return fail(ErrorKind::Initialization, "Vulkan instance creation failed");
		if (!createSurface())
			return fail(ErrorKind::Initialization, "Window surface creation failed");
		if (!selectGpuDevice())
			return fail(ErrorKind::Unsupported, "No suitable Vulkan device");

		EX_TRY(_pipelineCache.init(_device, _deviceProperties, _config.vulkan.pipelineFeedback, _allocator));
		return _swapchain.Create(_physicalDevice, _device, _surface, _window, _queueFamilyIndices,
			_allocator, _config.vulkan.forcedImageUsage, _config.vulkan.forcedPresentMode);
	}

	Result<> SandboxApp::runLoop()
	{
		auto previousTime = std::chrono::steady_clock::now();
		while (!_window.ShouldClose())
		{
			_window.Update();

			const auto currentTime = std::chrono::steady_clock::now();
			auto deltaTime = std::chrono::duration<float>(currentTime - previousTime).count();
			previousTime = currentTime;

			onUpdate(_fixedStep > 0 ? _fixedStep : deltaTime);
			EX_TRY(onRender());

			if (_config.vulkan.waitIdlePerFrame)
				EX_TRY(checkResult(vkDeviceWaitIdle(_device), "vkDeviceWaitIdle"));
		}
		return {};
	}

	void SandboxApp::shutdown(bool clientStarted, Result<>& status, std::string_view sample)
	{
		if (_device)
		{
			// Capture the original operation before a second failure during shutdown can mask it.
			if (!status)
				_fault.capture(status.error().result, status.error().message, sample, _deviceProperties, _faultDirectory);

			const auto idle = vkDeviceWaitIdle(_device);
			if (idle != VK_SUCCESS && !_fault.lost())
			{
				_fault.capture(idle, "vkDeviceWaitIdle (shutdown)", sample, _deviceProperties, _faultDirectory);
				if (status || idle == VK_ERROR_DEVICE_LOST)
					status = checkResult(idle, "vkDeviceWaitIdle (shutdown)");
			}

			if (clientStarted)
			{
				auto cleanup = onCleanup(idle == VK_SUCCESS && !_fault.lost());
				if (status && !cleanup)
					status = std::move(cleanup);
			}
			_pipelineCache.destroy(idle == VK_SUCCESS && !_fault.lost() && clientStarted);
			_swapchain.Destroy(_device, _allocator);
			vkDestroyDevice(_device, _allocator);
		}
		if (_surface) vkDestroySurfaceKHR(_instance, _surface, _allocator);
		if (_debugMessenger) DestroyDebugMessenger(_instance, _debugMessenger, _allocator);
		if (_instance) vkDestroyInstance(_instance, _allocator);
		if (_window.GetGLFWWindow()) _window.Shutdown();
	}
} // namespace Eugenix::Vulkan
