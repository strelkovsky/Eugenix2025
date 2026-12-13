#pragma once

#include "Vulkan.h"
#include "VulkanTypes.h"

namespace Eugenix::Vulkan
{

	// find memory type
	// buffer
	// image

	struct Buffer
	{
		VkBuffer buffer{ VK_NULL_HANDLE };
		VkDeviceMemory memory{ VK_NULL_HANDLE };
	};

	struct Image
	{
		VkImage image;
		VkDeviceMemory memory;
		// нужно ли это в Image?
		VkImageView imageView;
	};

	// TODO : также пока есть в SandboxApp
	inline uint32_t findMemoryType(VkPhysicalDeviceMemoryProperties deviceMemoryProperties, uint32_t typeFilter, VkMemoryPropertyFlags memoryProperties)
	{
		for (uint32_t i = 0; i < deviceMemoryProperties.memoryTypeCount; i++)
		{
			// Check if required memory type is allowed
			if ((typeFilter & (1 << i)) &&
				// Check if required properties are satisfied
				(deviceMemoryProperties.memoryTypes[i].propertyFlags & memoryProperties) == memoryProperties)
				return i;
		}

		throw std::runtime_error("failed to find suitable memory type!");
	}

	inline VkSampler CreateSampler(VkDevice device, 
		const VkAllocationCallbacks* allocator, 
		Render::Filter magFilter, 
		Render::Filter minFilter,
		Render::AddressMode mode, 
		float maxAnisotropy, 
		float minLod, 
		float maxLod)
	{
		VkSamplerCreateInfo ci{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
		ci.magFilter = to_vulkan(magFilter);
		ci.minFilter = to_vulkan(minFilter);
		ci.addressModeU = to_vulkan(mode);
		ci.addressModeV = to_vulkan(mode);
		ci.addressModeW = to_vulkan(mode);
		if (maxAnisotropy > 1.0f) // ???
			ci.anisotropyEnable = VK_TRUE;
		ci.maxAnisotropy = maxAnisotropy;
		ci.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
		ci.unnormalizedCoordinates = VK_FALSE;
		ci.compareEnable = VK_FALSE;
		ci.compareOp = VK_COMPARE_OP_ALWAYS;
		ci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
		ci.mipLodBias = 0.0f;
		ci.minLod = 0.0f;
		ci.maxLod = 0.0f;

		VkSampler sampler;

		if (vkCreateSampler(device, &ci, allocator, &sampler) != VK_SUCCESS)
			throw std::runtime_error("Failed to create textiure sampler.");

		return sampler;
	}

	inline void CreateImage(VkDevice device, const VkAllocationCallbacks* allocator, VkPhysicalDeviceMemoryProperties deviceMemoryProperties, uint32_t width, uint32_t height, VkFormat format, VkImageTiling tiling, VkImageUsageFlags usage, VkMemoryPropertyFlags properties, VkImage& image, VkDeviceMemory& imageMemory)
	{
		VkImageCreateInfo imageInfo{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
		imageInfo.imageType = VK_IMAGE_TYPE_2D;
		imageInfo.extent.width = width;
		imageInfo.extent.height = height;
		imageInfo.extent.depth = 1;
		imageInfo.mipLevels = 1;
		imageInfo.arrayLayers = 1;
		imageInfo.format = format;
		imageInfo.tiling = tiling;
		imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		imageInfo.usage = usage;
		imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
		imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

		VkImage createdImage{};
		if (vkCreateImage(device, &imageInfo, allocator, &createdImage) != VK_SUCCESS)
			throw std::runtime_error("Failed to create image.");
		image = createdImage;

		VkMemoryRequirements memRqmts;
		vkGetImageMemoryRequirements(device, image, &memRqmts);

		VkMemoryAllocateInfo allocInfo{};
		allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
		allocInfo.allocationSize = memRqmts.size;
		allocInfo.memoryTypeIndex = findMemoryType(deviceMemoryProperties, memRqmts.memoryTypeBits, properties);

		VkDeviceMemory memory{};
		if (vkAllocateMemory(device, &allocInfo, allocator, &memory) != VK_SUCCESS)
			throw std::runtime_error("Failed to allocate image memory.");
		imageMemory = memory;

		if (vkBindImageMemory(device, image, imageMemory, 0) != VK_SUCCESS)
			throw std::runtime_error("Failed to bind image memory.");
	}

	// TODO : move to Device?..
	inline VkImageView CreateImageView(
		VkDevice device, 
		const VkAllocationCallbacks* allocator,
		VkImage image, 
		VkFormat format, 
		Render::ImageAspect imageAspect)
	{
		VkImageViewCreateInfo ci{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
		ci.image = image;
		ci.viewType = VK_IMAGE_VIEW_TYPE_2D;
		ci.format = format;
		ci.subresourceRange.aspectMask = to_vulkan(imageAspect);
		ci.subresourceRange.baseMipLevel = 0;
		ci.subresourceRange.levelCount = 1;
		ci.subresourceRange.baseArrayLayer = 0;
		ci.subresourceRange.layerCount = 1;

		VkImageView imageView{ VK_NULL_HANDLE };
		if (vkCreateImageView(device, &ci, allocator, &imageView) != VK_SUCCESS)
			throw std::runtime_error("Failed to create image view.");

		return imageView;
	}

} // namespace Eugenix::Vulkan
