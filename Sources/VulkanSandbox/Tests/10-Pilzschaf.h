#pragma once

#pragma once

#include <vulkan/vk_enum_string_helper.h>

#include "App/SandboxApp.h"
#include "Render/Vulkan/Resources.h"
#include "Render/Vulkan/Texture.h"

namespace
{
	static Eugenix::Vulkan::AppConfig CreateConfig3()
	{
		Eugenix::Vulkan::AppConfig cfg;
		cfg.vulkan.enableSamplerAnisotropy = true;
		cfg.vulkan.forcedImageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT;
		cfg.vulkan.forcedPresentMode = VK_PRESENT_MODE_FIFO_KHR;
		return cfg;
	}
}

namespace Eugenix::Vulkan
{
	struct Model
	{
		Buffer vertexBuffer;
		Buffer indexBuffer;
		uint64_t numIndices;
		Texture albedoTexture;
	};

	Model createModel(const char* filename);
	void destroyModel(Model* model);
}

namespace Eugenix::Vulkan
{
	class PilzschafApp final : public SandboxApp
	{
	public:
		PilzschafApp() : SandboxApp(CreateConfig3())
		{

		}

	protected:
		Result<> onInit() override
		{
			return {};
		}

	private:
		VkRenderPass _renderPass{ VK_NULL_HANDLE };
	};
} // namespace Eugenix::Vulkan