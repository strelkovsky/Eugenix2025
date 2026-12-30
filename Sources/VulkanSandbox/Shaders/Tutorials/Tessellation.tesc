#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) vec3 cameraPosition;
    layout(offset=16) float tessLevel;
    layout(offset=32) int adaptive;
    layout(offset=48) mat4 viewProjection;
    layout(offset=112) float displacement;
    layout(offset=128) int wireframePass;
};


layout(vertices = 3) out;
layout(location=0) in vec2 uvVS[];
layout(location=0) out vec2 uvTC[];

// Both patches sharing an edge use its same endpoints, so they choose the
// same level and do not crack when the camera moves.
float edgeLevel(vec3 a, vec3 b) {
    if (adaptive == 0) return tessLevel;
    float d = distance(cameraPosition, (a + b) * 0.5);
    return clamp(tessLevel * 8.0 / max(d, 1.0), 1.0, tessLevel);
}
void main() {
    gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;
    uvTC[gl_InvocationID] = uvVS[gl_InvocationID];
    if (gl_InvocationID == 0) {
        vec3 a = gl_in[0].gl_Position.xyz;
        vec3 b = gl_in[1].gl_Position.xyz;
        vec3 c = gl_in[2].gl_Position.xyz;
        gl_TessLevelOuter[0] = edgeLevel(b, c);
        gl_TessLevelOuter[1] = edgeLevel(c, a);
        gl_TessLevelOuter[2] = edgeLevel(a, b);
        gl_TessLevelInner[0] = max(gl_TessLevelOuter[0], max(gl_TessLevelOuter[1], gl_TessLevelOuter[2]));
    }
}
