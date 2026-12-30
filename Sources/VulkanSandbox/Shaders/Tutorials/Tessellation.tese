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


layout(triangles, equal_spacing, ccw) in;
layout(location=0) in vec2 uvTC[];

layout(location=1) out vec3 worldPosition;

layout(location=2) out vec3 worldNormal;

layout(location=3) out vec2 surfaceUV;

layout(binding=5) uniform sampler2D heightMap;

float heightAt(vec2 uv) { return textureLod(heightMap, clamp(uv, 0.0, 1.0), 0.0).r; }
void projectVertex() {
    vec3 bary = gl_TessCoord;
    vec3 p = gl_in[0].gl_Position.xyz * bary.x + gl_in[1].gl_Position.xyz * bary.y + gl_in[2].gl_Position.xyz * bary.z;
    surfaceUV = uvTC[0] * bary.x + uvTC[1] * bary.y + uvTC[2] * bary.z;
    p.y += heightAt(surfaceUV) * displacement;
    vec2 texel = 1.0 / vec2(textureSize(heightMap, 0));
    float dx = (heightAt(surfaceUV + vec2(texel.x, 0)) - heightAt(surfaceUV - vec2(texel.x, 0))) / (2.0 * texel.x);
    float dz = (heightAt(surfaceUV + vec2(0, texel.y)) - heightAt(surfaceUV - vec2(0, texel.y))) / (2.0 * texel.y);
    worldNormal = normalize(vec3(-dx * displacement / 8.0, 1.0, -dz * displacement / 8.0));
    worldPosition = p;
    gl_Position = viewProjection * vec4(p, 1.0);
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}
