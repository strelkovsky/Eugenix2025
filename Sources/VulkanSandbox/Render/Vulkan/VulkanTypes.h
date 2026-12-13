#pragma once

#include <stdexcept>

#include "Render/Types.h"
#include "Vulkan.h"

namespace Eugenix::Vulkan
{
	inline VkImageAspectFlags to_vulkan(Render::ImageAspect aspect)
	{
		using enum Render::ImageAspect;

		switch (aspect)
		{
		case Color: return VK_IMAGE_ASPECT_COLOR_BIT;
		case Depth: return VK_IMAGE_ASPECT_DEPTH_BIT;
		default: throw std::invalid_argument("Invalid image aspect");
		}
	}

	inline VkFilter to_vulkan(Render::Filter filter)
	{
		using enum Render::Filter;

		switch (filter)
		{
		case Linear: return VK_FILTER_LINEAR;
		case Nearest: return VK_FILTER_NEAREST;
		default: throw std::invalid_argument("Invalid texture filter");
		}
	}

	inline VkSamplerAddressMode to_vulkan(Render::AddressMode mode)
	{
		using enum Render::AddressMode;

		switch (mode)
		{
		case Repeat: return VK_SAMPLER_ADDRESS_MODE_REPEAT;
		case ClampToEdge: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		default: throw std::invalid_argument("Invalid sampler address mode");
		}
	}
} // namespace Eugenix::Vulkan