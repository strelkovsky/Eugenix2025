#version 460
layout(binding=5) uniform sampler2D source;
layout(location=0) in vec2 uv;
layout(location=0) out vec4 color;
layout(push_constant) uniform Display { mat4 model; vec4 tint, params; ivec4 mode; } display;
void main()
{
    vec3 rgb=texture(source,vec2(uv.x,1.-uv.y)).rgb;
    if(display.mode.x==1)
        rgb=mix(rgb/12.92,pow(max((rgb+.055)/1.055,vec3(0)),vec3(2.4)),greaterThan(rgb,vec3(.04045)));
    color=vec4(rgb,1);
}
