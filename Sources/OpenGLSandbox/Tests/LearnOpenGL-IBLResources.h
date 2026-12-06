#pragma once

#include <stdexcept>
#include <string_view>

#include "Render/OpenGL/ShaderProgram.h"
#include "TestUtils.h"

namespace Eugenix::LearnIBL
{
    inline constexpr std::string_view convolution = R"glsl(
#version 460 core
layout(local_size_x = 8, local_size_y = 8) in;
layout(rgba16f, binding = 0) uniform writeonly imageCube destination;
uniform int mode;
uniform float roughness;
const float PI = 3.14159265359;

vec3 faceDirection(int face, vec2 p)
{
    if (face == 0) return normalize(vec3(1, -p.y, -p.x));
    if (face == 1) return normalize(vec3(-1, -p.y, p.x));
    if (face == 2) return normalize(vec3(p.x, 1, p.y));
    if (face == 3) return normalize(vec3(p.x, -1, -p.y));
    if (face == 4) return normalize(vec3(p.x, -p.y, 1));
    return normalize(vec3(-p.x, -p.y, -1));
}

vec3 environment(vec3 d)
{
    vec3 sky = mix(vec3(0.035, 0.045, 0.07), vec3(0.55, 0.75, 1.2), smoothstep(-0.15, 0.8, d.y));
    float window = pow(max(dot(d, normalize(vec3(-0.6, 0.7, 0.8))), 0.0), 300.0);
    return sky + vec3(12.0, 9.0, 6.0) * window;
}

mat3 frame(vec3 n)
{
    vec3 up = abs(n.z) < 0.999 ? vec3(0, 0, 1) : vec3(1, 0, 0);
    vec3 t = normalize(cross(up, n));
    return mat3(t, cross(n, t), n);
}

void main()
{
    ivec3 id = ivec3(gl_GlobalInvocationID);
    ivec2 size = imageSize(destination);
    if (id.x >= size.x || id.y >= size.y || id.z >= 6) return;
    vec2 p = (vec2(id.xy) + 0.5) / vec2(size) * 2.0 - 1.0;
    vec3 n = faceDirection(id.z, p);
    mat3 tbn = frame(n);
    vec3 result = vec3(0.0);
    float weight = 0.0;
    const uint count = 128u;
    for (uint i = 0u; i < count; ++i)
    {
        vec2 xi = vec2((float(i) + 0.5) / float(count), float(bitfieldReverse(i)) * 2.3283064365386963e-10);
        float phi = 2.0 * PI * xi.y;
        if (mode == 0)
        {
            vec3 local = vec3(sqrt(xi.x) * cos(phi), sqrt(xi.x) * sin(phi), sqrt(1.0 - xi.x));
            result += environment(tbn * local);
            weight += 1.0;
        }
        else
        {
            float a = max(roughness * roughness, 0.0001);
            float cosTheta = sqrt((1.0 - xi.x) / (1.0 + (a * a - 1.0) * xi.x));
            float sinTheta = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));
            vec3 h = normalize(tbn * vec3(sinTheta * cos(phi), sinTheta * sin(phi), cosTheta));
            vec3 l = normalize(reflect(-n, h));
            float ndl = max(dot(n, l), 0.0);
            result += environment(l) * ndl;
            weight += ndl;
        }
    }
    imageStore(destination, id, vec4(result / max(weight, 0.0001), 1.0));
}
)glsl";

    inline constexpr std::string_view brdfIntegration = R"glsl(
#version 460 core
layout(local_size_x = 8, local_size_y = 8) in;
layout(rg16f, binding = 0) uniform writeonly image2D destination;
const float PI = 3.14159265359;

float geometry(float nd, float roughness)
{
    float k = roughness * roughness / 2.0;
    return nd / max(nd * (1.0 - k) + k, 0.00001);
}

void main()
{
    ivec2 id = ivec2(gl_GlobalInvocationID.xy);
    ivec2 size = imageSize(destination);
    if (any(greaterThanEqual(id, size))) return;
    vec2 parameters = (vec2(id) + 0.5) / vec2(size);
    float ndv = parameters.x;
    float roughness = parameters.y;
    vec3 v = vec3(sqrt(max(1.0 - ndv * ndv, 0.0)), 0.0, ndv);
    vec2 sum = vec2(0.0);
    const uint count = 128u;
    for (uint i = 0u; i < count; ++i)
    {
        vec2 xi = vec2((float(i) + 0.5) / float(count), float(bitfieldReverse(i)) * 2.3283064365386963e-10);
        float a = roughness * roughness;
        float phi = 2.0 * PI * xi.y;
        float cosTheta = sqrt((1.0 - xi.x) / (1.0 + (a * a - 1.0) * xi.x));
        float sinTheta = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));
        vec3 h = vec3(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta);
        vec3 l = normalize(reflect(-v, h));
        float ndl = max(l.z, 0.0);
        float ndh = max(h.z, 0.0);
        float vdh = max(dot(v, h), 0.0);
        if (ndl > 0.0)
        {
            float visibility = geometry(ndv, roughness) * geometry(ndl, roughness) * vdh / max(ndh * ndv, 0.00001);
            float fc = pow(1.0 - vdh, 5.0);
            sum += vec2(1.0 - fc, fc) * visibility;
        }
    }
    imageStore(destination, id, vec4(sum / float(count), 0.0, 1.0));
}
)glsl";

    inline Render::OpenGL::ShaderProgram makeCompute(std::string_view source)
    {
        using namespace Render;
        auto stage = CreateStage(source, ShaderStageType::Compute);
        OpenGL::ShaderProgram program;
        try
        {
            program.Create();
            program.AttachStage(stage).Build();
            stage.Destroy();
            return program;
        }
        catch (...)
        {
            stage.Destroy();
            if (program.NativeHandle()) program.Destroy();
            throw;
        }
    }

    class Resources
    {
    public:
        void Create()
        {
            _convolution = makeCompute(convolution);
            _brdfProgram = makeCompute(brdfIntegration);
            makeCube(_diffuse, 32, 1);
            makeCube(_specular, 128, 5);
            glCreateTextures(GL_TEXTURE_2D, 1, &_brdf);
            glTextureStorage2D(_brdf, 1, GL_RG16F, 128, 128);
            glTextureParameteri(_brdf, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTextureParameteri(_brdf, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTextureParameteri(_brdf, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(_brdf, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

            _convolution.Bind();
            _convolution.SetUniform("mode", 0);
            glBindImageTexture(0, _diffuse, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
            glDispatchCompute(4, 4, 6);
            _convolution.SetUniform("mode", 1);
            for (int level = 0; level < 5; ++level)
            {
                const int size = 128 >> level;
                _convolution.SetUniform("roughness", float(level) / 4.0f);
                glBindImageTexture(0, _specular, level, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
                glDispatchCompute((size + 7) / 8, (size + 7) / 8, 6);
            }
            _brdfProgram.Bind();
            glBindImageTexture(0, _brdf, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RG16F);
            glDispatchCompute(16, 16, 1);
            glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
            glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA8);
        }

        void Bind() const
        {
            glBindSampler(0, 0);
            glBindSampler(1, 0);
            glBindSampler(2, 0);
            glBindTextureUnit(0, _diffuse);
            glBindTextureUnit(1, _specular);
            glBindTextureUnit(2, _brdf);
        }

        void Destroy()
        {
            glDeleteTextures(1, &_diffuse);
            glDeleteTextures(1, &_specular);
            glDeleteTextures(1, &_brdf);
            _convolution.Destroy();
            _brdfProgram.Destroy();
        }

    private:
        static void makeCube(GLuint& texture, int size, int levels)
        {
            glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &texture);
            glTextureStorage2D(texture, levels, GL_RGBA16F, size, size);
            glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, levels > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
            glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTextureParameteri(texture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(texture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTextureParameteri(texture, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
        }

        GLuint _diffuse{};
        GLuint _specular{};
        GLuint _brdf{};
        Render::OpenGL::ShaderProgram _convolution;
        Render::OpenGL::ShaderProgram _brdfProgram;
    };
}
