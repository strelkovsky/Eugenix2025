#version 460

layout(std140, binding = 0) uniform Bloom
{
    vec4 params; // Tent radius in source texels, coarse-level weight.
};
layout(binding = 5) uniform sampler2D source;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;

void main()
{
    vec2 stepUV = params.x / textureSize(source, 0);
    vec3 light = vec3(0);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
        {
            float weight = float((2 - abs(x)) * (2 - abs(y)));
            light += texture(source, uv + vec2(x, y) * stepUV).rgb * weight;
        }
    // Alpha blending mixes with the finer level already in the attachment.
    color = vec4(light / 16.0, params.y);
}
