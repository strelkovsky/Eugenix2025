#version 460
#extension GL_EXT_nonuniform_qualifier : require
layout(binding=13) uniform sampler2D textures[4];
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) vec2 center;
    layout(offset=16) vec2 halfSize;
    layout(offset=32) int textureIndex;
};


layout(location=0) in vec2 uv;

layout(location=0) out vec4 color;

void main()
{
    color = texture(textures[nonuniformEXT(textureIndex)], uv);
}
