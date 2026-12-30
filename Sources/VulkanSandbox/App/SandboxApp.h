#pragma once

#include <chrono>
#include <string_view>

#include "Render/Vulkan/PipelineCache.h"
#include "Render/Vulkan/Context.h"
#include "Render/Vulkan/VulkanConfig.h"
#include "Render/Vulkan/Presentation.h"
#include "Render/Vulkan/Vulkan.h"

#include "Engine/CompileConfig.h"
#include "Engine/Core/Platform.h"

#include "SandboxCompileConfig.h"
#include "Window.h"

namespace Eugenix::Vulkan
{
	struct DebugConfig
	{
		bool showRenderStats{ true };
	};

	struct AppConfig
	{
		WindowConfig window;
		VulkanConfig vulkan;
		DebugConfig debug;
	};

	class SandboxApp
	{
	public:
		SandboxApp(const AppConfig& config = {});
		virtual ~SandboxApp() = default;

		int Run(std::string_view sample = {});

	private:
		VulkanDeviceContext _context;

	protected:
		const VulkanDeviceInfo& _vk{ _context.info() };
		DeviceFault& deviceFault() { return _context.fault(); }

		virtual Result<> onInit() = 0;
		virtual Result<> onCleanup(bool) { return {}; }
		virtual void onUpdate(float) {}
		virtual Result<> onRender() { return {}; }

		float _fixedStep{};

		AppConfig _config{};
		std::chrono::steady_clock::time_point _runStart{};

		Window _window{};

		PipelineCache _pipelineCache;
		Presentation _presentation;
		const Swapchain& _swapchain{ _presentation.swapchain() };

	private:
		Result<> initRuntime();
		Result<> runLoop();
		void shutdown(bool clientStarted, Result<>& status, std::string_view sample);
	};
} // namespace Eugenix::Vulkan
