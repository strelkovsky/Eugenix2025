#pragma once

#include <algorithm>
#include <string_view>

#include <imgui.h>
#include <glm/glm.hpp>

#include "App/SandboxApp.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/VertexArray.h"
#include "LearnOpenGL-IBLResources.h"
#include "TestUtils.h"

namespace Eugenix::LearnComputeImage
{
    inline constexpr std::string_view compute = R"glsl(
#version 460 core
layout(local_size_x = 8, local_size_y = 8) in;
layout(rgba16f, binding = 0) uniform writeonly image2D destination;
uniform float time;
uniform int mode;
void main()
{
    ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
    ivec2 size = imageSize(destination);
    if (any(greaterThanEqual(pixel, size))) return;
    vec2 uv = (vec2(pixel) + 0.5) / vec2(size);
    vec3 result = vec3(fract(uv.x + time * 0.12), uv.y, 0.25);
    if (mode == 1)
    {
        vec2 group = vec2(gl_WorkGroupID.xy);
        result = vec3(fract(group.x * 0.173), fract(group.y * 0.137), 0.4);
    }
    if (mode == 2)
    {
        result = vec3(vec2(gl_LocalInvocationID.xy) / 7.0, 0.25);
    }
    imageStore(destination, pixel, vec4(result, 1.0));
}
)glsl";

    inline constexpr std::string_view vertex = R"glsl(
#version 460 core
out vec2 uv;
void main()
{
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";

    inline constexpr std::string_view fragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D imageTexture;
out vec4 color;
void main() { color = texture(imageTexture, uv); }
)glsl";
}

namespace Eugenix
{
    class LearnOpenGLComputeImageApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _compute = LearnIBL::makeCompute(LearnComputeImage::compute);
            _screen = MakeShaderProgram(LearnComputeImage::vertex, LearnComputeImage::fragment);
            _array.Create();
            glCreateTextures(GL_TEXTURE_2D, 1, &_texture);
            glTextureStorage2D(_texture, 1, GL_RGBA16F, imageWidth, imageHeight);
            glTextureParameteri(_texture, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTextureParameteri(_texture, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTextureParameteri(_texture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(_texture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            if (!_paused) _time += std::min(deltaTime, 0.1f);
        }

        void onRender() override
        {
            if (width() <= 0 || height() <= 0) return;
            _compute.Bind();
            _compute.SetUniform("time", _time);
            _compute.SetUniform("mode", _mode);
            glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
            glBindImageTexture(0, _texture, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);
            glDispatchCompute((imageWidth + 7) / 8, (imageHeight + 7) / 8, 1);
            glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT);
            glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA8);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            Render::OpenGL::Commands::Viewport(0, 0, width(), height());
            glDisable(GL_DEPTH_TEST);
            glDisable(GL_BLEND);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _screen.Bind();
            _screen.SetUniform("imageTexture", 0);
            glBindSampler(0, 0);
            glBindTextureUnit(0, _texture);
            _array.Bind();
            Render::OpenGL::Commands::DrawVertices(Render::PrimitiveType::Triangles, 3);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(400, 150), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Compute Image");
            const char* modes[] = { "Gradient", "Work groups", "Local invocations" };
            ImGui::Combo("View", &_mode, modes, IM_ARRAYSIZE(modes));
            ImGui::Checkbox("Pause", &_paused);
            ImGui::Text("Image %d x %d; groups 8 x 8", imageWidth, imageHeight);
            ImGui::End();
        }

        void onCleanup() override
        {
            glDeleteTextures(1, &_texture);
            _array.Destroy();
            _compute.Destroy();
            _screen.Destroy();
        }

    private:
        static constexpr int imageWidth = 513;
        static constexpr int imageHeight = 377;
        Render::OpenGL::ShaderProgram _compute;
        Render::OpenGL::ShaderProgram _screen;
        Render::OpenGL::VertexArray _array;
        GLuint _texture{};
        float _time{};
        int _mode{};
        bool _paused{};
    };
}
