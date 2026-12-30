#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) vec3 attractorA;
    layout(offset=80) vec3 attractorB;
    layout(offset=96) float pointSize;
    layout(offset=112) vec4 pointColor;
};


layout(location=0) out vec4 color;

void main()
{
    float radius = length(gl_PointCoord * 2.0 - 1.0);
    if (radius > 1.0)
    {
        discard;
    }
    float alpha = pointColor.a * (1.0 - smoothstep(0.35, 1.0, radius));
    color = vec4(pointColor.rgb, alpha);
}
