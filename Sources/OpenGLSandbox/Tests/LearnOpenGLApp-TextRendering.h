#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <ft2build.h>
#include FT_FREETYPE_H
#include <imgui.h>
#include <glm/glm.hpp>

#include "App/SandboxApp.h"
#include "Core/Data.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/VertexArray.h"
#include "TestUtils.h"

namespace Eugenix::LearnTextRendering
{
    inline constexpr std::string_view vertex = R"glsl(
#version 460 core
layout(location = 0) in vec4 vertex;
uniform vec2 viewportSize;
out vec2 uv;
void main()
{
    vec2 ndc = vertex.xy / viewportSize * 2.0 - 1.0;
    gl_Position = vec4(ndc, 0.0, 1.0);
    uv = vertex.zw;
}
)glsl";

    inline constexpr std::string_view fragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D glyph;
uniform vec3 textColor;
out vec4 color;
void main()
{
    color = vec4(textColor, texture(glyph, uv).r);
}
)glsl";

    struct Glyph
    {
        GLuint texture{};
        int width{};
        int height{};
        int bearingX{};
        int bearingY{};
        long advance{};
    };
}

namespace Eugenix
{
    class LearnOpenGLTextRenderingApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _program = MakeShaderProgram(LearnTextRendering::vertex, LearnTextRendering::fragment);
            _vertices.Create();
            _vertices.Storage(Core::Data{ nullptr, 6 * sizeof(glm::vec4) }, GL_DYNAMIC_STORAGE_BIT);
            _array.Create();
            _array.AttachVertices(0, _vertices, sizeof(glm::vec4));
            _array.Attribute({ 0, 4, Render::DataType::Float, false, 0 });
            loadGlyphs();
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onRender() override
        {
            if (width() <= 0 || height() <= 0) return;
            Render::OpenGL::Commands::Viewport(0, 0, width(), height());
            glDisable(GL_DEPTH_TEST);
            glDisable(GL_CULL_FACE);
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glClearColor(0.025f, 0.035f, 0.055f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _program.Bind();
            _program.SetUniform("viewportSize", glm::vec2(float(width()), float(height())));
            _program.SetUniform("glyph", 0);
            glBindSampler(0, 0);
            _array.Bind();
            drawText("LearnOpenGL: Text Rendering", 40.0f, float(height()) * 0.52f, _scale, _color);
            drawText(
                "FreeType glyphs + OpenGL alpha blending", 40.0f, float(height()) * 0.40f,
                _scale * 0.65f, { 0.65f, 0.8f, 1.0f }
            );
            drawText("ASCII: 0123456789  Aa Bb Cc", 40.0f, float(height()) * 0.30f, _scale * 0.65f, { 1.0f, 0.72f, 0.3f });
            glDisable(GL_BLEND);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Text Rendering");
            ImGui::SliderFloat("Scale", &_scale, 0.4f, 2.0f);
            ImGui::ColorEdit3("Text color", &_color.x);
            ImGui::TextUnformatted("Rasterized once at 48 px; ASCII only.");
            ImGui::End();
        }

        void onCleanup() override
        {
            for (auto& glyph : _glyphs)
            {
                glDeleteTextures(1, &glyph.texture);
                glyph.texture = 0;
            }
            _array.Destroy();
            _vertices.Destroy();
            _program.Destroy();
        }

    private:
        static std::filesystem::path findFont()
        {
            auto directory = std::filesystem::current_path();
            while (!directory.empty())
            {
                const auto font = directory / "Deps/imgui/misc/fonts/Roboto-Medium.ttf";
                if (std::filesystem::exists(font)) return font;
                const auto parent = directory.parent_path();
                if (parent == directory) break;
                directory = parent;
            }
            throw std::runtime_error("Cannot find Roboto-Medium.ttf in project dependencies");
        }

        void loadGlyphs()
        {
            const auto font = findFont().string();
            FT_Library library{};
            FT_Face face{};
            if (FT_Init_FreeType(&library)) throw std::runtime_error("FreeType initialization failed");
            if (FT_New_Face(library, font.c_str(), 0, &face))
            {
                FT_Done_FreeType(library);
                throw std::runtime_error("Cannot load the tutorial font");
            }
            FT_Set_Pixel_Sizes(face, 0, 48);
            GLint oldAlignment = 4;
            glGetIntegerv(GL_UNPACK_ALIGNMENT, &oldAlignment);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            for (unsigned int c = 32; c < _glyphs.size(); ++c)
            {
                if (FT_Load_Char(face, c, FT_LOAD_RENDER)) continue;
                auto& glyph = _glyphs[c];
                const auto& bitmap = face->glyph->bitmap;
                glyph.width = int(bitmap.width);
                glyph.height = int(bitmap.rows);
                glyph.bearingX = face->glyph->bitmap_left;
                glyph.bearingY = face->glyph->bitmap_top;
                glyph.advance = face->glyph->advance.x;
                if (glyph.width == 0 || glyph.height == 0) continue;
                std::vector<uint8_t> pixels(size_t(glyph.width) * glyph.height);
                for (int y = 0; y < glyph.height; ++y)
                {
                    const auto* row = bitmap.buffer + y * bitmap.pitch;
                    for (int x = 0; x < glyph.width; ++x) pixels[size_t(y) * glyph.width + x] = row[x];
                }
                glCreateTextures(GL_TEXTURE_2D, 1, &glyph.texture);
                glTextureStorage2D(glyph.texture, 1, GL_R8, glyph.width, glyph.height);
                glTextureSubImage2D(glyph.texture, 0, 0, 0, glyph.width, glyph.height, GL_RED, GL_UNSIGNED_BYTE, pixels.data());
                glTextureParameteri(glyph.texture, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                glTextureParameteri(glyph.texture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTextureParameteri(glyph.texture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTextureParameteri(glyph.texture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            }
            glPixelStorei(GL_UNPACK_ALIGNMENT, oldAlignment);
            FT_Done_Face(face);
            FT_Done_FreeType(library);
        }

        void drawText(std::string_view text, float x, float baseline, float scale, const glm::vec3& color)
        {
            _program.SetUniform("textColor", color);
            for (unsigned char c : text)
            {
                if (c >= _glyphs.size()) continue;
                const auto& glyph = _glyphs[c];
                const float left = x + glyph.bearingX * scale;
                const float bottom = baseline - (glyph.height - glyph.bearingY) * scale;
                const float right = left + glyph.width * scale;
                const float top = bottom + glyph.height * scale;
                if (glyph.texture)
                {
                    const std::array<glm::vec4, 6> vertices =
                    {{
                        { left, top, 0, 0 }, { left, bottom, 0, 1 }, { right, bottom, 1, 1 },
                        { left, top, 0, 0 }, { right, bottom, 1, 1 }, { right, top, 1, 0 }
                    }};
                    _vertices.Update(Core::MakeData(&vertices));
                    glBindTextureUnit(0, glyph.texture);
                    Render::OpenGL::Commands::DrawVertices(Render::PrimitiveType::Triangles, 6);
                }
                x += float(glyph.advance) / 64.0f * scale;
            }
        }

        std::array<LearnTextRendering::Glyph, 128> _glyphs{};
        Render::OpenGL::Buffer _vertices;
        Render::OpenGL::VertexArray _array;
        Render::OpenGL::ShaderProgram _program;
        glm::vec3 _color{ 0.9f, 0.9f, 0.8f };
        float _scale{ 1.0f };
    };
}
