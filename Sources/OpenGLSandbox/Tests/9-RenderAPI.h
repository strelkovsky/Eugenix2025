#pragma once

#include <glm/glm.hpp>

// TODO : materialBlocks, UBO, UBO_PREFIX from tapio
// + перенести из GameProgramming простые и понятные uniform блоки

namespace
{
	class Camera;
	class Model;
	class Scene;

	class Renderer
	{
	public:
		void Submit(const Model& model, glm::mat4 modelMatrix);

		void Render(Scene& scene, Camera& camera);
	};
}
