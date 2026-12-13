#pragma once
#include "Tutorials/RasterLesson.h"
#include <ft2build.h>
#include FT_FREETYPE_H
namespace Eugenix::Vulkan::Tutorial
{
    namespace LearnTextRenderingData
    {
        struct Glyph
        {
            Texture* texture{};
            int width{};
            int height{};
            int bearingX{};
            int bearingY{};
            long advance{};
        };
    } // namespace LearnTextRenderingData

    class LearnOpenGLTextRenderingApp final : public RasterLesson
    {
      public:
        LearnOpenGLTextRenderingApp(const char* title, int frames) : RasterLesson(title, frames)
        {
            _program.program.blend = Blend::Alpha;
        }

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::vec2 viewportSize{};
            alignas(16) glm::vec3 textColor{};
        };
        Pass<ProgramParams> _program{{"TextRendering.vert", "TextRendering.frag"}};
        static constexpr uint32_t maxGlyphs = 256;
        uint32_t _nextGlyph{};

      protected:
        Result<> prepareSample() override
        {

            EX_ASSIGN(_vertices, storage(maxGlyphs * 6 * sizeof(glm::vec4), nullptr));

            EX_TRY(_array.vertices(0, _vertices, sizeof(glm::vec4)));
            _array.attribute(0, 4, 0);
            EX_TRY(loadGlyphs());
            return {};
        }

        Result<> drawSample() override
        {

            if (width() <= 0 || height() <= 0)
                return {};

            clearColor(0.025f, 0.035f, 0.055f, 1.0f);
            start(false);
            use(_program);
            _program.params.viewportSize = glm::vec2(float(width()), float(height()));

            _nextGlyph = 0;
            select(_array);
            EX_TRY(drawText("LearnOpenGL: Text Rendering", 40.0f, float(height()) * 0.52f, _scale, _color));
            EX_TRY(drawText("FreeType glyphs + Vulkan alpha blending", 40.0f, float(height()) * 0.40f,
                            _scale * 0.65f, {0.65f, 0.8f, 1.0f}));
            EX_TRY(drawText("ASCII: 0123456789  Aa Bb Cc", 40.0f, float(height()) * 0.30f, _scale * 0.65f,
                            {1.0f, 0.72f, 0.3f}));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Text Rendering");
            ImGui::SliderFloat("Scale", &_scale, 0.4f, 2.0f);
            ImGui::ColorEdit3("Text color", &_color.x);
            ImGui::TextUnformatted("Rasterized once at 48 px; ASCII only.");
            ImGui::End();
            return {};
        }

      private:
        Result<> loadGlyphs()
        {
            const std::string font = TUTORIAL_FONT;
            FT_Library library{};
            FT_Face face{};
            if (FT_Init_FreeType(&library))
                return fail(ErrorKind::Initialization, "FreeType initialization failed");
            std::unique_ptr<FT_LibraryRec_, decltype(&FT_Done_FreeType)> owner(library, FT_Done_FreeType);
            if (FT_New_Face(library, font.c_str(), 0, &face))
            {

                return fail(ErrorKind::Asset, "Cannot load the tutorial font");
            }
            std::unique_ptr<FT_FaceRec_, decltype(&FT_Done_Face)> holder(face, FT_Done_Face);
            FT_Set_Pixel_Sizes(face, 0, 48);

            for (unsigned int c = 32; c < _glyphs.size(); ++c)
            {
                if (FT_Load_Char(face, c, FT_LOAD_RENDER))
                    continue;
                auto& glyph = _glyphs[c];
                const auto& bitmap = face->glyph->bitmap;
                glyph.width = int(bitmap.width);
                glyph.height = int(bitmap.rows);
                glyph.bearingX = face->glyph->bitmap_left;
                glyph.bearingY = face->glyph->bitmap_top;
                glyph.advance = face->glyph->advance.x;
                if (glyph.width == 0 || glyph.height == 0)
                    continue;
                std::vector<uint8_t> pixels(size_t(glyph.width) * glyph.height);
                for (int y = 0; y < glyph.height; ++y)
                {
                    const auto* row = bitmap.buffer + y * bitmap.pitch;
                    for (int x = 0; x < glyph.width; ++x)
                        pixels[size_t(y) * glyph.width + x] = row[x];
                }
                EX_ASSIGN(glyph.texture, this->pixels(glyph.width, glyph.height, VK_FORMAT_R8_UNORM,
                                                      pixels.data(), pixels.size()));
            }
            return {};
        }

        Result<> drawText(std::string_view text, float x, float baseline, float scale, const glm::vec3& color)
        {
            _program.params.textColor = color;
            for (unsigned char c : text)
            {
                if (c >= _glyphs.size())
                    continue;
                const auto& glyph = _glyphs[c];
                const float left = x + glyph.bearingX * scale;
                const float bottom = baseline - (glyph.height - glyph.bearingY) * scale;
                const float right = left + glyph.width * scale;
                const float top = bottom + glyph.height * scale;
                if (glyph.texture)
                {
                    const std::array<glm::vec4, 6> vertices = {{{left, top, 0, 0},
                                                                {left, bottom, 0, 1},
                                                                {right, bottom, 1, 1},
                                                                {left, top, 0, 0},
                                                                {right, bottom, 1, 1},
                                                                {right, top, 1, 0}}};
                    if (_nextGlyph >= maxGlyphs)
                        return fail(ErrorKind::InvalidState, "Text vertex buffer full");
                    auto first = _nextGlyph++ * 6;
                    EX_TRY(_vertices->write(vertices.data(), sizeof(vertices), first * sizeof(glm::vec4)));
                    bindings.textures[0] = glyph.texture;
                    EX_TRY(this->vertices(6, 1, first));
                }
                x += float(glyph.advance) / 64.0f * scale;
            }
            return {};
        }

        std::array<LearnTextRenderingData::Glyph, 128> _glyphs{};
        Buffer* _vertices{};
        Mesh _array;

        glm::vec3 _color{0.9f, 0.9f, 0.8f};
        float _scale{1.0f};
    };
} // namespace Eugenix::Vulkan::Tutorial
