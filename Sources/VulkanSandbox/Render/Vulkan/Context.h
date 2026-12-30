#pragma once

#include <filesystem>
#include <string_view>

#include "DeviceFault.h"
#include "Result.h"
#include "DeviceInfo.h"

namespace Eugenix
{
	class Window;
}

namespace Eugenix::Vulkan
{
	enum class DeviceDiagnostics { Off, Fault, Checkpoints };

	class VulkanDeviceContext final
	{
	public:
		VulkanDeviceContext() = default;
		~VulkanDeviceContext();
		VulkanDeviceContext(const VulkanDeviceContext&) = delete;
		VulkanDeviceContext& operator=(const VulkanDeviceContext&) = delete;

		static Result<DeviceDiagnostics> diagnosticsFromEnvironment();

		Result<> initialize(const Window& window, const VulkanConfig& request, DeviceDiagnostics diagnostics,
			VkAllocationCallbacks* allocator = nullptr);

		// Wait before releasing child resources. Preserve the first failure for the device fault report.
		bool waitForShutdown(Result<>& status, std::string_view sample);
		void destroy();

		const VulkanDeviceInfo& info() const { return _info; }
		DeviceFault& fault() { return _fault; }

	private:
		Result<> createInstance(const Window& window, uint32_t apiVersion);
		Result<> selectDevice(const VulkanConfig& request, DeviceDiagnostics diagnostics);
		bool createDevice(VulkanDeviceInfo& candidate, DeviceDiagnostics diagnostics);

		VulkanDeviceInfo _info;
		VkDebugUtilsMessengerEXT _debugMessenger{};
		DeviceFault _fault;
		std::filesystem::path _faultDirectory;
	};
} // namespace Eugenix::Vulkan
