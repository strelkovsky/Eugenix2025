#version 460
layout(binding = 5) uniform sampler2D albedo;
layout(location = 0) in vec2 uv;

void main()
{
    if (texture(albedo, uv).a < .38)
        discard;
}
