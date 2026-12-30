#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) mat4 model;
    layout(offset=128) vec3 objectColor;
};


layout(location=0) out vec3 worldNormal;

const vec3 vertices[8] = vec3[8](
    vec3(-0.5, -0.5, -0.5), vec3(0.5, -0.5, -0.5),
    vec3( 0.5,  0.5, -0.5), vec3(-0.5, 0.5, -0.5),
    vec3(-0.5, -0.5,  0.5), vec3(0.5, -0.5, 0.5),
    vec3( 0.5,  0.5,  0.5), vec3(-0.5, 0.5, 0.5)
);
const int indices[36] = int[36](
    0, 2, 1, 0, 3, 2,  4, 5, 6, 4, 6, 7,
    0, 4, 7, 0, 7, 3,  1, 2, 6, 1, 6, 5,
    3, 7, 6, 3, 6, 2,  0, 1, 5, 0, 5, 4
);
const vec3 normals[6] = vec3[6](
    vec3(0, 0, -1), vec3(0, 0, 1), vec3(-1, 0, 0),
    vec3(1, 0, 0), vec3(0, 1, 0), vec3(0, -1, 0)
);

void projectVertex()
{
    worldNormal = normals[gl_VertexIndex / 6];
    gl_Position = viewProjection * model * vec4(vertices[indices[gl_VertexIndex]], 1.0);
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
