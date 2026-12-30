#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) int face;
};


layout(location=0) in vec2 uv;
layout(binding=5) uniform samplerCube depthCube;

layout(location=0) out vec4 color;

void main()
{
    vec2 p = uv * 2.0 - 1.0;
    vec3 direction;
    if (face == 0) direction = vec3(1, -p.y, -p.x);
    else if (face == 1) direction = vec3(-1, -p.y, p.x);
    else if (face == 2) direction = vec3(p.x, 1, p.y);
    else if (face == 3) direction = vec3(p.x, -1, -p.y);
    else if (face == 4) direction = vec3(p.x, -p.y, 1);
    else direction = vec3(-p.x, -p.y, -1);
    float normalizedDistance = texture(depthCube, direction).r;
    color = vec4(vec3(normalizedDistance), 1.0);
}
