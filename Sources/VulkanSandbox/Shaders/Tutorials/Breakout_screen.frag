#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) int effect;
    layout(offset=16) float time;
};


layout(location=0) in vec2 uv;
layout(binding=5) uniform sampler2D scene;

layout(location=0) out vec4 color;
void main()
{
    vec2 coord = uv;
    if (effect == 1) coord.x += sin(coord.y * 40.0 + time * 25.0) * 0.005;
    vec3 result = texture(scene, coord).rgb;
    if (effect == 2) result = vec3(1.0) - result;
    color = vec4(result, 1.0);
}
