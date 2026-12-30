#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) float houseSize;
    layout(offset=16) float aspectCorrection;
};


layout(points) in;
layout(triangle_strip, max_vertices = 5) out;
layout(location=0) in PointData
{
    vec3 color;
} pointIn[];

layout(location=0) out vec3 fragmentColor;

void emitHouseVertex(vec2 offset, vec3 color)
{
    fragmentColor = color;
    gl_Position = gl_in[0].gl_Position + vec4(offset * vec2(aspectCorrection, 1.0) * houseSize, 0.0, 0.0);
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
    EmitVertex();
}

void main()
{
    emitHouseVertex(vec2(-1.0, -1.0), pointIn[0].color);
    emitHouseVertex(vec2( 1.0, -1.0), pointIn[0].color);
    emitHouseVertex(vec2(-1.0,  0.3), pointIn[0].color);
    emitHouseVertex(vec2( 1.0,  0.3), pointIn[0].color);
    emitHouseVertex(vec2( 0.0,  1.0), vec3(1.0));
    EndPrimitive();
}
