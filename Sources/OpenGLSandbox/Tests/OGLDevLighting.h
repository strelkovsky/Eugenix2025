#pragma once

#include "OGLDevMath.h"

class BaseLight
{
public:
	glm::vec3 color = glm::vec3(1.0, 1.0f, 1.0);
	float ambientIntensity = 0.0f;
	float diffuseIntensity = 0.0f; // интенсивность диффузного освещения
};

class DirectionalLight : public BaseLight
{
public:
	glm::vec3 worldDirection = glm::vec3{ 0.0f, 0.0f, 0.0f }; // вектор направления в мировом пространстве
};

struct LightAttenuation
{
	float constant = 1.0f;
	float linear = 0.0f;
	float exp = 0.0f;
};

class PointLight : public BaseLight
{
public:
	glm::vec3 worldPosition = glm::vec3{ 0.0f, 0.0f, 0.0f };
	LightAttenuation attenuation;
};

class SpotLight : public PointLight
{
public:
	glm::vec3 worldDirection = glm::vec3(0.0f, 0.0f, 0.0f);
	float cutoff = 0.0f;
};