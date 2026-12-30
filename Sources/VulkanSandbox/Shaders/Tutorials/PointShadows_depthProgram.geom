#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) vec3 lightPosition;
    layout(offset=80) float farPlane;
    layout(offset=96) mat4 shadowMatrices[6];
};


layout(triangles) in;
layout(triangle_strip, max_vertices = 18) out;

layout(location=0) out vec3 fragmentWorldPosition;

void main()
{
    for (int face = 0; face < 6; ++face)
    {
        for (int vertex = 0; vertex < 3; ++vertex)
        {
            gl_Layer = face;
            fragmentWorldPosition = gl_in[vertex].gl_Position.xyz;
            gl_Position = shadowMatrices[face] * gl_in[vertex].gl_Position;
            gl_Position.z=.5*(gl_Position.z+gl_Position.w);
            EmitVertex();
        }
        EndPrimitive();
    }
}
