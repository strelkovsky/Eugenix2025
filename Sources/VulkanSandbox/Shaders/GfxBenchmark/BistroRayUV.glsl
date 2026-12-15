layout(std430, binding = 2) readonly buffer Vertices { uvec4 vertices[]; };
layout(std430, binding = 3) readonly buffer Indices { uint indices[]; };

vec2 vertexUV(uint i)
{
    uint id = indices[i];
#ifdef PACKED_VERTICES
    return decodeUV(vertices[id]);
#else
    return uintBitsToFloat(vertices[2u * id + 1u].zw);
#endif
}
