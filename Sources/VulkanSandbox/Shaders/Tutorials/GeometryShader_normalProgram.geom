#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) float normalLength;
};


layout(triangles) in;
layout(line_strip, max_vertices = 6) out;
layout(location=0) in VertexData
{
    vec3 worldPosition;
    vec3 worldNormal;
} vertexIn[];

layout(location=0) out vec3 fragmentColor;

void main()
{
    for (int i = 0; i < 3; ++i)
    {
        vec3 n = normalize(vertexIn[i].worldNormal);
        vec3 start = vertexIn[i].worldPosition + n * 0.005;
        fragmentColor = vec3(1.0, 0.3, 0.05);
        gl_Position = viewProjection * vec4(start, 1.0);
        gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
    EmitVertex();
        fragmentColor = vec3(1.0, 0.9, 0.15);
        gl_Position = viewProjection * vec4(start + n * normalLength, 1.0);
        gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
    EmitVertex();
        EndPrimitive();
    }
}
