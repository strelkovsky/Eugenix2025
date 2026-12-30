#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) float displacement;
};


layout(triangles) in;
layout(triangle_strip, max_vertices = 3) out;
layout(location=0) in VertexData
{
    vec3 worldPosition;
    vec3 worldNormal;
} vertexIn[];

layout(location=0) out vec3 fragmentColor;

void main()
{
    vec3 edgeA = vertexIn[1].worldPosition - vertexIn[0].worldPosition;
    vec3 edgeB = vertexIn[2].worldPosition - vertexIn[0].worldPosition;
    vec3 faceNormal = normalize(cross(edgeA, edgeB));
    float diffuse = max(dot(faceNormal, normalize(vec3(0.5, 1.0, 1.0))), 0.0);
    for (int i = 0; i < 3; ++i)
    {
        vec3 world = vertexIn[i].worldPosition + faceNormal * displacement;
        fragmentColor = vec3(0.18, 0.52, 0.90) * (0.25 + 0.75 * diffuse);
        gl_Position = viewProjection * vec4(world, 1.0);
        gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
    EmitVertex();
    }
    EndPrimitive();
}
