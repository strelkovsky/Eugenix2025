#pragma once

#include "LegacySampleApp.h"

namespace Eugenix::Vulkan
{
	class ClearAreaApp final : public LegacySampleApp
	{
	private:
		VkClearColorValue clearColor() const override { return {{0.025f, 0.085f, 0.18f, 1.0f}}; }
	};
} // namespace Eugenix::Vulkan
