#version 460

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 0) out vec3 worldPosition;
layout(location = 1) out vec3 worldNormal;

#ifdef DEFERRED
layout(location = 2) in vec2 uv;
layout(location = 2) out vec2 texCoord;
layout(location = 3) flat out vec3 tint;
#else
layout(location = 2) flat out float metallic;
layout(location = 3) flat out float roughness;
#endif

// All five passes store viewProjection after the original per-object matrix.
layout(std140, binding = 0) uniform Parameters
{
    layout(offset = 64) mat4 viewProjection;
};

struct Instance
{
    mat4 model;
    vec4 attributes;
};

layout(std430, binding = 2) readonly buffer InstanceData
{
    Instance instances[];
};

void main()
{
    Instance item = instances[gl_InstanceIndex];
    vec4 world = item.model * vec4(position, 1.0);
    worldPosition = world.xyz;
    worldNormal = transpose(inverse(mat3(item.model))) * normal;
#ifdef DEFERRED
    texCoord = uv;
    tint = item.attributes.rgb;
#else
    metallic = item.attributes.x;
    roughness = item.attributes.y;
#endif
    gl_Position = viewProjection * world;
    gl_Position.z = 0.5 * (gl_Position.z + gl_Position.w);
}
