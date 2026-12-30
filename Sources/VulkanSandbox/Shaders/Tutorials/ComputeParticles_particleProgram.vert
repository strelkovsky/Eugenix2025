#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) float pointSize;
    layout(offset=80) vec4 pointColor;
};


layout(location = 0) in vec4 position;

void projectVertex()
{
    gl_Position = viewProjection * position;
    gl_PointSize = pointSize;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
