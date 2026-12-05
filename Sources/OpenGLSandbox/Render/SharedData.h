#pragma once

#include <glm/glm.hpp>

namespace Eugenix::Render::Data
{
	enum struct TextureBinbing : uint32_t
	{
		Albedo = 0,
		Normal = 1,
		Specular = 3
	};

	enum struct UboBinding : uint32_t
	{
		Transform = 0,
		Camera = 1
	};

	// UBOs
	struct Camera
	{
		glm::mat4 view{ 1.0f };
		glm::mat4 proj{ 1.0f };
	};

} // namespace Eugenix::Render::Data
