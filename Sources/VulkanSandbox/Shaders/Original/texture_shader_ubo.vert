#version 460 core

layout (location = 0) in vec3 pos;
layout (location = 1) in vec2 texCoord;

layout (binding = 0, std140) uniform u_transform
{
    mat4 model;
};

layout (binding = 1, std140) uniform u_camera
{
    mat4 view;
    mat4 proj;
};

out vec2 v_TexCoord;

void main()
{
	gl_Position = proj * view * model * vec4(pos, 1.0);
	v_TexCoord = texCoord;
}