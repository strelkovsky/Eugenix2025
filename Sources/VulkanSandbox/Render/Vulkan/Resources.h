#pragma once
#include "DeviceMemory.h"

#include "Vulkan.h"
#include "VulkanTypes.h"

namespace Eugenix::Vulkan
{
	[[nodiscard]] inline Result<VkSampler> CreateSampler(VkDevice device,
		const VkAllocationCallbacks* allocator, 
		Render::Filter magFilter, 
		Render::Filter minFilter,
		Render::AddressMode mode, 
		float maxAnisotropy, 
		float minLod, 
		float maxLod)
	{
		VkSamplerCreateInfo ci{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
		EX_ASSIGN(ci.magFilter, to_vulkan(magFilter));
		EX_ASSIGN(ci.minFilter, to_vulkan(minFilter));
		EX_ASSIGN(ci.addressModeU, to_vulkan(mode));
		EX_ASSIGN(ci.addressModeV, to_vulkan(mode));
		EX_ASSIGN(ci.addressModeW, to_vulkan(mode));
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

		EX_TRY(checkResult(vkCreateSampler(device, &ci, allocator, &sampler), "vkCreateSampler"));

		return sampler;
	}

	[[nodiscard]] inline Result<VkImageView> CreateImageView(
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
		EX_ASSIGN(ci.subresourceRange.aspectMask, to_vulkan(imageAspect));
		ci.subresourceRange.baseMipLevel = 0;
		ci.subresourceRange.levelCount = 1;
		ci.subresourceRange.baseArrayLayer = 0;
		ci.subresourceRange.layerCount = 1;

		VkImageView imageView{ VK_NULL_HANDLE };
		EX_TRY(checkResult(vkCreateImageView(device, &ci, allocator, &imageView), "vkCreateImageView"));

		return imageView;
	}

} // namespace Eugenix::Vulkan
