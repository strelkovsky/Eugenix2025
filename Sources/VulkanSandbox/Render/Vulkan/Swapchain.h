#pragma once

#include <algorithm>

#include "App/Window.h"

#include "Vulkan.h"
#include "Resources.h"

namespace
{
	Eugenix::Vulkan::Result<VkSurfaceFormatKHR> chooseFormat(VkPhysicalDevice device, VkSurfaceKHR surface)
	{
		uint32_t formatCount{};
		if (vkGetPhysicalDeviceSurfaceFormatsKHR(device, surface, &formatCount, nullptr) != VK_SUCCESS || !formatCount)
			return Eugenix::Vulkan::fail(Eugenix::Vulkan::ErrorKind::Initialization, "Failed to query surface formats.");
		std::vector<VkSurfaceFormatKHR> availableFormats{ formatCount };
		if (vkGetPhysicalDeviceSurfaceFormatsKHR(device, surface, &formatCount, availableFormats.data()) != VK_SUCCESS || !formatCount)
			return Eugenix::Vulkan::fail(Eugenix::Vulkan::ErrorKind::Initialization, "Failed to query surface formats.");
		availableFormats.resize(formatCount);

		for (const auto& availableFormat : availableFormats)
		{
			if (availableFormat.format == VK_FORMAT_B8G8R8A8_SRGB && availableFormat.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
				return availableFormat;
		}

		return availableFormats[0];
	}

	Eugenix::Vulkan::Result<VkPresentModeKHR> choosePresentMode(VkPhysicalDevice device, VkSurfaceKHR surface)
	{
		uint32_t presentModeCount{};
		if (vkGetPhysicalDeviceSurfacePresentModesKHR(device, surface, &presentModeCount, nullptr) != VK_SUCCESS || !presentModeCount)
			return Eugenix::Vulkan::fail(Eugenix::Vulkan::ErrorKind::Initialization, "Failed to query surface presentmodes.");
		std::vector<VkPresentModeKHR> availablePresentModes{ presentModeCount };
		if (vkGetPhysicalDeviceSurfacePresentModesKHR(device, surface, &presentModeCount, availablePresentModes.data()) != VK_SUCCESS || !presentModeCount)
			return Eugenix::Vulkan::fail(Eugenix::Vulkan::ErrorKind::Initialization, "Failed to query surface presentmodes.");
		availablePresentModes.resize(presentModeCount);

		for (const auto& availablePresentMode : availablePresentModes)
		{
			if (availablePresentMode == VK_PRESENT_MODE_MAILBOX_KHR)
				return availablePresentMode;
		}

		return VK_PRESENT_MODE_FIFO_KHR;
	}
}

namespace Eugenix::Vulkan
{
	// Swapchain: presents rendered images to the screen.
	struct Swapchain
	{
		// кол-во кадров, которые мы можем обрабатывать одновременно.
		//  оличество кадров Ђв полЄтеї Ч сколько кадров мы можем готовить параллельно,
		// прежде чем GPU закончит предыдущие. ƒва Ч хороша€ базова€ величина.
		VkPresentModeKHR PresentMode() const { return _presentMode; }
		bool CanCapture() const { return _canCapture; }

		static constexpr int MAX_FRAMES_IN_FLIGHT = 2;

		Result<> Create(
			VkPhysicalDevice physicalDevice, 
			VkDevice device, 
			VkSurfaceKHR surface, 
			const Window& window, 
			const QueueFamilyIndices& familyIndices,
			const VkAllocationCallbacks* allocator,
			std::optional<VkImageUsageFlags> forcedImageUsage = std::nullopt, // VK_IMAGE_USAGE_TRANSFER_DST_BIT to render images to a separate image first; e.g. post-processing;
			std::optional<VkPresentModeKHR> forcedPresentMode = std::nullopt)
		{
			VkSurfaceCapabilitiesKHR surfaceCaps;
			if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice, surface, &surfaceCaps) != VK_SUCCESS)
				return fail(ErrorKind::Initialization, "Swapchain creation failed");

			uint32_t imageCount = surfaceCaps.minImageCount + 1;
			if (surfaceCaps.maxImageCount > 0 && imageCount > surfaceCaps.maxImageCount)
				imageCount = surfaceCaps.maxImageCount;

			VkSurfaceFormatKHR format{};
			VkPresentModeKHR presentMode{};
			EX_ASSIGN(format, chooseFormat(physicalDevice, surface));
			EX_ASSIGN(presentMode, choosePresentMode(physicalDevice, surface));
			
			if (surfaceCaps.currentExtent.width != std::numeric_limits<uint32_t>::max())
			{
				_extent = surfaceCaps.currentExtent;
			}
			else
			{
				VkExtent2D actualExtent =
				{
					static_cast<uint32_t>(window.GetWidth()),
					static_cast<uint32_t>(window.GetHeight()),
				};

				actualExtent.width = std::clamp(actualExtent.width, surfaceCaps.minImageExtent.width, surfaceCaps.maxImageExtent.width);
				actualExtent.height = std::clamp(actualExtent.height, surfaceCaps.minImageExtent.height, surfaceCaps.maxImageExtent.height);

				_extent = actualExtent;
			}

			_imageFormat = format.format;

			auto swapchainInfo = VkSwapchainCreateInfoKHR
			{
				.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
				.surface = surface,
				.minImageCount = imageCount,
				.imageFormat = format.format,
				.imageColorSpace = format.colorSpace,
				.imageExtent = _extent,
				.imageArrayLayers = 1,
				.imageUsage = forcedImageUsage.value_or(VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) |
				              (surfaceCaps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT),
				.preTransform = surfaceCaps.currentTransform,
				.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
				.presentMode = forcedPresentMode.value_or(presentMode),
				.clipped = VK_TRUE
			};

			uint32_t queueFamilyIndices[] = { *familyIndices.graphics, *familyIndices.present};

			if (*familyIndices.graphics != *familyIndices.present)
			{
				// images can be used across multiple queue families without explicit ownership transfers
				swapchainInfo.imageSharingMode = VK_SHARING_MODE_CONCURRENT; 
				swapchainInfo.queueFamilyIndexCount = 2;
				swapchainInfo.pQueueFamilyIndices = queueFamilyIndices;
			}
			else
			{
				// an image is owned by one queue family at a time and ownership must be explicitly transferred before using in another queue family
				swapchainInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE; 
				swapchainInfo.queueFamilyIndexCount = 0;
				swapchainInfo.pQueueFamilyIndices = nullptr;
			}

			VkSwapchainKHR swapchain{};
			_presentMode = swapchainInfo.presentMode;
			_canCapture = (swapchainInfo.imageUsage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;
			EX_TRY(checkResult(vkCreateSwapchainKHR(device, &swapchainInfo, allocator, &swapchain), "vkCreateSwapchainKHR"));
			_swapchain = swapchain;
			EX_TRY(checkResult(vkGetSwapchainImagesKHR(device, _swapchain, &imageCount, nullptr), "vkGetSwapchainImagesKHR"));
			if (!imageCount)
				return fail(ErrorKind::Initialization, "Swapchain has no images");

			_images.resize(imageCount);
			EX_TRY(checkResult(vkGetSwapchainImagesKHR(device, _swapchain, &imageCount, _images.data()), "vkGetSwapchainImagesKHR"));
			if (!imageCount)
				return fail(ErrorKind::Initialization, "Swapchain has no images");

			_images.resize(imageCount);
			_imageViews.resize(imageCount);
			for (uint32_t i = 0; i < imageCount; i++)
			{
				EX_ASSIGN(_imageViews[i], CreateImageView(device, allocator, _images[i], _imageFormat, Render::ImageAspect::Color));
			}

			return {};
		}

		void Destroy(VkDevice device, const VkAllocationCallbacks* allocator)
		{
			for (auto imageView : _imageViews)
			{
				vkDestroyImageView(device, imageView, allocator);
			}

			vkDestroySwapchainKHR(device, _swapchain, allocator);
			_swapchain = VK_NULL_HANDLE;
			_imageViews.clear();
			_images.clear();
		}

		VkResult Present(
			VkDevice device,      // TODO : cache it in this class on creation
			VkQueue presentQueue, // TODO : cache it in this class on creation
			const std::vector<VkSemaphore>& renderFinishedSemaphores, 
			uint32_t imageIndex)
		{
			VkSwapchainKHR swapChains[] = { _swapchain };
			VkPresentInfoKHR presentInfo{ VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
			presentInfo.waitSemaphoreCount = static_cast<uint32_t>(renderFinishedSemaphores.size());
			presentInfo.pWaitSemaphores = renderFinishedSemaphores.data();
			presentInfo.swapchainCount = 1;
			presentInfo.pSwapchains = swapChains;
			presentInfo.pImageIndices = &imageIndex;
			presentInfo.pResults = nullptr;

			return vkQueuePresentKHR(presentQueue, &presentInfo);
		}

		const std::vector<VkImageView>& ImageViews() const
		{
			return _imageViews;
		}

		const std::vector<VkImage>& Images() const
		{
			return _images;
		}

		VkExtent2D Extent() const
		{
			return _extent;
		}

		// TODO : or ImageCount()??
		uint32_t ImageCount() const
		{
			return static_cast<uint32_t>(_images.size());
		}

		const VkFormat ImageFormat() const
		{
			return _imageFormat;
		}

		VkSwapchainKHR NativeHandle() const
		{
			return _swapchain;
		}

	private:
		VkSwapchainKHR _swapchain{ VK_NULL_HANDLE };

		VkPresentModeKHR _presentMode{};
		bool _canCapture{};
		VkExtent2D _extent{};

		VkFormat _imageFormat;
		std::vector<VkImage> _images{};
		std::vector<VkImageView> _imageViews{};
	};
} // namespace Eugenix::Vulkan