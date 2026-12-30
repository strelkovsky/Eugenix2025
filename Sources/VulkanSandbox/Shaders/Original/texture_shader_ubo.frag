#version 460 core

in vec2 v_TexCoord;

layout (location = 0) out vec4 FragColor;

uniform sampler2D u_Texture;

void main()
{
	FragColor = texture(u_Texture, v_TexCoord);
}