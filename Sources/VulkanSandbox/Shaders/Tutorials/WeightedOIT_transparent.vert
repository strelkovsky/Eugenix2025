#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) vec4 rect;
    layout(offset=16) float depth;
    layout(offset=32) vec4 tint;
    layout(offset=48) int weighted;
};


layout(location=0) out vec2 uv;
void projectVertex()
{
    const vec2 points[6] = vec2[6](vec2(0,0), vec2(1,0), vec2(1,1), vec2(0,0), vec2(1,1), vec2(0,1));
    uv = points[gl_VertexIndex];
    gl_Position = vec4(rect.xy + uv * rect.zw, depth, 1.0);
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
