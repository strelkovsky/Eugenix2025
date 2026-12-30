#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 view;
    layout(offset=128) mat4 projection;
    layout(offset=192) vec3 tint;
};


layout(location=0) in vec3 viewPosition;
layout(location=1) in vec3 viewNormal;

layout(location=0) out vec4 positionOut;
layout(location=1) out vec4 normalOut;
layout(location=2) out vec4 colorOut;
void main() {
    positionOut=vec4(viewPosition,1.0);
    normalOut=vec4(normalize(viewNormal),1.0);
    colorOut=vec4(tint,1.0);
}
