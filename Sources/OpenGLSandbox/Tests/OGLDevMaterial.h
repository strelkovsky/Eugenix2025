#pragma once

#include <glm/glm.hpp>

#include "Render/OpenGL/Texture2D.h"

class OGLDevMaterial
{
public:
	glm::vec3 ambientColor{ 0.0f, 0.0f, 0.0f };
	glm::vec3 diffuseColor{ 0.0f, 0.0f, 0.0f };
	glm::vec3 specularColor{ 0.0f, 0.0f, 0.0f };

	// TODO: need to deallocate these
	Eugenix::Render::OpenGL::Texture2D diffuse;
	Eugenix::Render::OpenGL::Texture2D specularComponent;
};
