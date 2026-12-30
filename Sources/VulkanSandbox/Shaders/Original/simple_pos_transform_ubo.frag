#version 460 core

layout (location = 0) out vec4 FragColor;

layout (binding = 2, std140) uniform u_material
{
	vec4 albedo;
};

void main()
{
	FragColor = albedo;
}