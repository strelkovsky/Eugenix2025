#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) vec3 attractorA;
    layout(offset=80) vec3 attractorB;
    layout(offset=96) float pointSize;
    layout(offset=112) vec4 pointColor;
};


void projectVertex()
{
    vec3 position = gl_VertexIndex == 0 ? attractorA : attractorB;
    gl_Position = viewProjection * vec4(position, 1.0);
    gl_PointSize = pointSize;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
