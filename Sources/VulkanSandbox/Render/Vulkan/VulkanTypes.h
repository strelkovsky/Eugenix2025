#pragma once

#include "Result.h"

#include "Render/Types.h"
#include "Vulkan.h"

namespace Eugenix::Vulkan
{
	[[nodiscard]] inline Result<VkImageAspectFlags> to_vulkan(Render::ImageAspect aspect)
	{
		using enum Render::ImageAspect;

		switch (aspect)
		{
		case Color: return VK_IMAGE_ASPECT_COLOR_BIT;
		case Depth: return VK_IMAGE_ASPECT_DEPTH_BIT;
		default: return fail(ErrorKind::InvalidState, "Invalid image aspect");
		}
	}

	[[nodiscard]] inline Result<VkFilter> to_vulkan(Render::Filter filter)
	{
		using enum Render::Filter;

		switch (filter)
		{
		case Linear: return VK_FILTER_LINEAR;
		case Nearest: return VK_FILTER_NEAREST;
		default: return fail(ErrorKind::InvalidState, "Invalid texture filter");
		}
	}

	[[nodiscard]] inline Result<VkSamplerAddressMode> to_vulkan(Render::AddressMode mode)
	{
		using enum Render::AddressMode;

		switch (mode)
		{
		case Repeat: return VK_SAMPLER_ADDRESS_MODE_REPEAT;
		case ClampToEdge: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		default: return fail(ErrorKind::InvalidState, "Invalid sampler address mode");
		}
	}
} // namespace Eugenix::Vulkan