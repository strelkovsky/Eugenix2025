#pragma once

#include <glm/glm.hpp>

namespace Eugenix::Scene
{
	enum struct LightType
	{
		Ambient,
		Directional,
		Point,
		Spot
	};

	struct Light
	{
		LightType type;

		glm::vec3 color{ 1.0f };
		glm::vec3 position{ 0.0f }; // TODO : move to SceneObject
		glm::vec3 direction{ 0.0f };
	};
} // namespace Eugenix::Scene
