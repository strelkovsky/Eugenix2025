#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) vec3 cameraPosition;
    layout(offset=80) float gridRadius;
    layout(offset=96) float cellSize;
    layout(offset=112) float minPixels;
    layout(offset=128) int showAxes;
};


layout(location=0) out vec3 worldPosition;

const vec2 corners[6] = vec2[6](
    vec2(-1.0, -1.0), vec2( 1.0, -1.0), vec2( 1.0,  1.0),
    vec2(-1.0, -1.0), vec2( 1.0,  1.0), vec2(-1.0,  1.0)
);

void projectVertex()
{
    vec2 xz = cameraPosition.xz + corners[gl_VertexIndex] * gridRadius;
    worldPosition = vec3(xz.x, 0.0, xz.y);
    gl_Position = viewProjection * vec4(worldPosition, 1.0);
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
