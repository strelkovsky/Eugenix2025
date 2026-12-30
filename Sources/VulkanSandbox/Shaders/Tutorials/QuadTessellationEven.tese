#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) float outerLeft;
    layout(offset=16) float outerBottom;
    layout(offset=32) float outerRight;
    layout(offset=48) float outerTop;
    layout(offset=64) float innerHorizontal;
    layout(offset=80) float innerVertical;
    layout(offset=96) mat4 viewProjection;
    layout(offset=160) int wireframePass;
};
layout(quads, fractional_even_spacing, ccw) in;

layout(location=0) out vec2 uv;

void projectVertex()
{
    float u = gl_TessCoord.x;
    float v = gl_TessCoord.y;
    vec4 bottom = mix(gl_in[0].gl_Position, gl_in[1].gl_Position, u);
    vec4 top = mix(gl_in[3].gl_Position, gl_in[2].gl_Position, u);
    vec4 position = mix(bottom, top, v);
    uv = vec2(u, v);
    gl_Position = viewProjection * position;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
