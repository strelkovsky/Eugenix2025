#pragma once

#include <array>
#include <stdexcept>
#include <string_view>

#include <imgui.h>
#include <glm/glm.hpp>

#include "App/SandboxApp.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/VertexArray.h"
#include "TestUtils.h"

namespace Eugenix::LearnWeightedOIT
{
    inline constexpr std::string_view shapeVertex = R"glsl(
#version 460 core
uniform vec4 rect;
uniform float depth;
out vec2 uv;
void main()
{
    const vec2 points[6] = vec2[6](vec2(0,0), vec2(1,0), vec2(1,1), vec2(0,0), vec2(1,1), vec2(0,1));
    uv = points[gl_VertexID];
    gl_Position = vec4(rect.xy + uv * rect.zw, depth, 1.0);
}
)glsl";

    inline constexpr std::string_view opaqueFragment = R"glsl(
#version 460 core
uniform vec4 tint;
out vec4 color;
void main() { color = tint; }
)glsl";

    inline constexpr std::string_view transparentFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform vec4 tint;
uniform int weighted;
layout(location = 0) out vec4 accumulation;
layout(location = 1) out float revealage;
void main()
{
    if (length(uv - 0.5) > 0.5) discard;
    if (weighted == 0)
    {
        accumulation = tint;
        revealage = 0.0;
        return;
    }
    float weight = clamp(pow(min(1.0, tint.a * 10.0) + 0.01, 3.0) * 100.0 *
                         pow(1.0 - gl_FragCoord.z * 0.9, 3.0), 0.01, 300.0);
    accumulation = vec4(tint.rgb * tint.a, tint.a) * weight;
    revealage = tint.a;
}
)glsl";

    inline constexpr std::string_view screenVertex = R"glsl(
#version 460 core
out vec2 uv;
void main()
{
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";

    inline constexpr std::string_view screenFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D opaqueColor;
uniform sampler2D accumTexture;
uniform sampler2D revealTexture;
uniform int mode;
out vec4 color;
void main()
{
    vec3 opaque = texture(opaqueColor, uv).rgb;
    if (mode == 0) { color = vec4(opaque, 1.0); return; }
    vec4 accum = texture(accumTexture, uv);
    float reveal = texture(revealTexture, uv).r;
    vec3 transparent = accum.rgb / max(accum.a, 0.00001);
    vec3 result = transparent * (1.0 - reveal) + opaque * reveal;
    if (mode == 2) result = vec3(reveal);
    if (mode == 3) result = transparent;
    color = vec4(result, 1.0);
}
)glsl";
}

namespace Eugenix
{
    class LearnOpenGLWeightedOITApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            using namespace LearnWeightedOIT;
            _opaque = MakeShaderProgram(shapeVertex, opaqueFragment);
            _transparent = MakeShaderProgram(shapeVertex, transparentFragment);
            _screen = MakeShaderProgram(screenVertex, screenFragment);
            _array.Create();
            createTargets();
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onRender() override
        {
            if (width() <= 0 || height() <= 0) return;
            glBindFramebuffer(GL_FRAMEBUFFER, _framebuffer);
            Render::OpenGL::Commands::Viewport(0, 0, targetWidth, targetHeight);
            glNamedFramebufferDrawBuffer(_framebuffer, GL_COLOR_ATTACHMENT0);
            glDisable(GL_BLEND);
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_CULL_FACE);
            glClearColor(0.035f, 0.055f, 0.09f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _array.Bind();
            _opaque.Bind();
            draw(_opaque, { -0.12f, -0.8f, 0.24f, 1.6f }, -0.2f, { 0.24f, 0.25f, 0.27f, 1.0f });

            const bool weighted = _mode != 0;
            if (weighted)
            {
                const std::array<GLenum, 2> targets = { GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2 };
                glNamedFramebufferDrawBuffers(_framebuffer, 2, targets.data());
                const std::array<float, 4> zero = { 0, 0, 0, 0 };
                const std::array<float, 4> one = { 1, 1, 1, 1 };
                glClearNamedFramebufferfv(_framebuffer, GL_COLOR, 0, zero.data());
                glClearNamedFramebufferfv(_framebuffer, GL_COLOR, 1, one.data());
                glEnable(GL_BLEND);
                glBlendEquationi(0, GL_FUNC_ADD);
                glBlendEquationi(1, GL_FUNC_ADD);
                glBlendFunci(0, GL_ONE, GL_ONE);
                glBlendFunci(1, GL_ZERO, GL_ONE_MINUS_SRC_COLOR);
            }
            else
            {
                glEnable(GL_BLEND);
                glBlendEquation(GL_FUNC_ADD);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            }
            glDepthMask(GL_FALSE);
            _transparent.Bind();
            _transparent.SetUniform("weighted", weighted);
            const std::array<glm::vec4, 3> rectangles =
            {{
                { -0.8f, -0.5f, 1.0f, 1.0f },
                { -0.5f, -0.25f, 1.0f, 1.0f },
                { -0.2f, -0.5f, 1.0f, 1.0f }
            }};
            const std::array<glm::vec3, 3> colors =
            {{
                { 1.0f, 0.12f, 0.1f }, { 0.15f, 0.85f, 0.2f }, { 0.12f, 0.35f, 1.0f }
            }};
            for (int i = 0; i < 3; ++i)
            {
                const int index = _reverse ? 2 - i : i;
                draw(_transparent, rectangles[index], 0.6f - index * 0.5f, glm::vec4(colors[index], _alpha));
            }
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            Render::OpenGL::Commands::Viewport(0, 0, width(), height());
            glDisable(GL_DEPTH_TEST);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _screen.Bind();
            _screen.SetUniform("opaqueColor", 0);
            _screen.SetUniform("accumTexture", 1);
            _screen.SetUniform("revealTexture", 2);
            _screen.SetUniform("mode", _mode);
            glBindSampler(0, 0);
            glBindSampler(1, 0);
            glBindSampler(2, 0);
            glBindTextureUnit(0, _opaqueColor);
            glBindTextureUnit(1, _accumulation);
            glBindTextureUnit(2, _revealage);
            Render::OpenGL::Commands::DrawVertices(Render::PrimitiveType::Triangles, 3);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(420, 170), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Weighted OIT");
            const char* modes[] = { "Alpha blending", "Weighted OIT", "Revealage", "Weighted color" };
            ImGui::Combo("View", &_mode, modes, IM_ARRAYSIZE(modes));
            ImGui::SliderFloat("Opacity", &_alpha, 0.05f, 0.95f);
            ImGui::Checkbox("Reverse draw order", &_reverse);
            ImGui::TextUnformatted("Opaque bar occludes the farther circles.");
            ImGui::End();
        }

        void onCleanup() override
        {
            glDeleteFramebuffers(1, &_framebuffer);
            glDeleteRenderbuffers(1, &_depth);
            glDeleteTextures(1, &_opaqueColor);
            glDeleteTextures(1, &_accumulation);
            glDeleteTextures(1, &_revealage);
            _array.Destroy();
            _opaque.Destroy();
            _transparent.Destroy();
            _screen.Destroy();
        }

    private:
        static void draw(Render::OpenGL::ShaderProgram& program, const glm::vec4& rect, float depth, const glm::vec4& tint)
        {
            program.SetUniform("rect", rect);
            program.SetUniform("depth", depth);
            program.SetUniform("tint", tint);
            Render::OpenGL::Commands::DrawVertices(Render::PrimitiveType::Triangles, 6);
        }

        static void makeTexture(GLuint& texture, GLenum format)
        {
            glCreateTextures(GL_TEXTURE_2D, 1, &texture);
            glTextureStorage2D(texture, 1, format, targetWidth, targetHeight);
            glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTextureParameteri(texture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(texture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }

        void createTargets()
        {
            glCreateFramebuffers(1, &_framebuffer);
            makeTexture(_opaqueColor, GL_RGBA16F);
            makeTexture(_accumulation, GL_RGBA16F);
            makeTexture(_revealage, GL_R16F);
            glNamedFramebufferTexture(_framebuffer, GL_COLOR_ATTACHMENT0, _opaqueColor, 0);
            glNamedFramebufferTexture(_framebuffer, GL_COLOR_ATTACHMENT1, _accumulation, 0);
            glNamedFramebufferTexture(_framebuffer, GL_COLOR_ATTACHMENT2, _revealage, 0);
            glCreateRenderbuffers(1, &_depth);
            glNamedRenderbufferStorage(_depth, GL_DEPTH_COMPONENT24, targetWidth, targetHeight);
            glNamedFramebufferRenderbuffer(_framebuffer, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, _depth);
            if (glCheckNamedFramebufferStatus(_framebuffer, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            {
                throw std::runtime_error("Failed to create weighted OIT framebuffer");
            }
        }

        static constexpr int targetWidth = 800;
        static constexpr int targetHeight = 600;
        Render::OpenGL::ShaderProgram _opaque;
        Render::OpenGL::ShaderProgram _transparent;
        Render::OpenGL::ShaderProgram _screen;
        Render::OpenGL::VertexArray _array;
        GLuint _framebuffer{};
        GLuint _depth{};
        GLuint _opaqueColor{};
        GLuint _accumulation{};
        GLuint _revealage{};
        float _alpha{ 0.55f };
        int _mode{ 1 };
        bool _reverse{};
    };
}
