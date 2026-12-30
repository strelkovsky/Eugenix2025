#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) int useIndirect;
    layout(offset=80) int directObjectIndex;
};


layout(location = 0) in vec3 position;

struct ObjectData
{
    mat4 model;
    vec4 color;
};
layout(std430, binding = 1) readonly buffer Objects
{
    ObjectData objects[];
};

layout(location=0) out vec3 worldPosition;

layout(location=1) flat out vec3 objectColor;

void projectVertex()
{
    int objectIndex = useIndirect != 0 ? gl_DrawID : directObjectIndex;
    ObjectData object = objects[objectIndex];
    vec4 world = object.model * vec4(position, 1.0);
    worldPosition = world.xyz;
    objectColor = object.color.rgb;
    gl_Position = viewProjection * world;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
