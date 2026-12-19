struct Material
{
    uvec4 maps;
    vec4 flags;
};
layout(std430, binding = 1) readonly buffer Materials { Material materials[]; };
