#include "lessons.glsl"

layout(set = 0, binding = 0, std140) uniform Camera
{
    mat4 vp, inverseVP;
    vec4 eye;
    ivec4 options;
} frame;

layout(push_constant) uniform Object
{
    mat4 model;
    vec4 color, params;
    ivec4 mode;
} obj;
#define lesson frame.options.x
#define option frame.options.y

struct Vertex
{
    vec4 position, normal, uv, weights;
    ivec4 joints;
};
