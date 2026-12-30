#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 world;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) vec3 tint;
};


layout(location=0) in vec3 worldPosition;

layout(location=1) in vec3 worldNormal;

layout(location=2) in vec2 texCoord;
layout(binding=5) uniform sampler2D albedoTexture;

layout(location = 0) out vec4 outPosition;
layout(location = 1) out vec4 outAlbedo;
layout(location = 2) out vec4 outNormal;
layout(location = 3) out vec2 outUV;
void main() {
    outPosition = vec4(worldPosition, 1.0);
    outAlbedo = vec4(texture(albedoTexture, texCoord).rgb * tint, 1.0);
    outNormal = vec4(normalize(worldNormal), 1.0);
    outUV = texCoord;
}
