#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{

    class OGLDevBindlessTextures59App final : public RasterLesson
    {
      public:
        OGLDevBindlessTextures59App(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.vulkan.descriptorIndexing = true;
        }

      private:
        struct alignas(16) BoundProgramParams
        {
            alignas(16) glm::vec2 center{};
            alignas(16) glm::vec2 halfSize{};
        };
        Pass<BoundProgramParams> _boundProgram{
            {"BindlessTextures_boundProgram.vert", "BindlessTextures_boundProgram.frag"}};
        struct alignas(16) BindlessProgramParams
        {
            alignas(16) glm::vec2 center{};
            alignas(16) glm::vec2 halfSize{};
            alignas(16) int textureIndex{};
        };
        Pass<BindlessProgramParams> _bindlessProgram{
            {"BindlessTextures_bindlessProgram.vert", "BindlessTextures_bindlessProgram.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createTextures());
            _available = _useBindless = _config.vulkan.descriptorIndexing;
            return {};
        }

        void update(float deltaTime) override
        {
            if (_animate)
            {
                _animationTime += deltaTime;
                if (_animationTime >= 0.75f)
                {
                    _animationTime = std::fmod(_animationTime, 0.75f);
                    _firstTexture = (_firstTexture + 1) % textureCount;
                }
            }
        }

        Result<> drawSample() override
        {

            clearColor(0.06f, 0.08f, 0.12f, 1.0f);
            start();

            const bool bindless = _available && _useBindless;
            if (bindless)
                bindings.table = _textures;
            const float aspect = float(width()) / float(height());
            const float halfWidth = 0.22f;
            const glm::vec2 halfSize(halfWidth, halfWidth * aspect);
            select(_vertexArray);
            for (int i = 0; i < textureCount; ++i)
            {
                const int index = (_firstTexture + i) % textureCount;
                const glm::vec2 center(i % 2 == 0 ? -0.30f : 0.30f, i / 2 == 0 ? 0.36f : -0.36f);
                if (bindless)
                {
                    use(_bindlessProgram);
                    _bindlessProgram.params.center = center;
                    _bindlessProgram.params.halfSize = halfSize;
                    _bindlessProgram.params.textureIndex = index;
                }
                else
                {
                    use(_boundProgram);
                    _boundProgram.params.center = center;
                    _boundProgram.params.halfSize = halfSize;
                    bindings.textures[0] = _textures[index];
                }
                EX_TRY(vertices(6));
            }

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(430.0f, 170.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 59: Bindless textures");
            ImGui::Text("Bindless path: %s", _available ? "available" : "unavailable");
            if (!_available)
            {
                ImGui::TextWrapped("%s", "Sampled image array indexing unavailable");
            }
            ImGui::BeginDisabled(!_available);
            ImGui::Checkbox("Use descriptor array", &_useBindless);
            ImGui::EndDisabled();
            ImGui::Checkbox("Animate texture selection", &_animate);
            ImGui::SliderInt("First texture", &_firstTexture, 0, textureCount - 1);
            ImGui::TextUnformatted("Four draws; texture index is uniform per draw.");
            ImGui::End();
            return {};
        }

      private:
        Result<> createTextures()
        {

            constexpr int size = 128;
            const std::array<glm::vec3, textureCount> palette = {
                {{0.95f, 0.28f, 0.22f}, {0.20f, 0.68f, 0.95f}, {0.30f, 0.83f, 0.40f}, {0.95f, 0.70f, 0.18f}}};
            for (int index = 0; index < textureCount; ++index)
            {
                std::vector<uint8_t> image(size * size * 4);
                for (int y = 0; y < size; ++y)
                {
                    for (int x = 0; x < size; ++x)
                    {
                        bool bright = false;
                        switch (index)
                        {
                        case 0:
                            bright = (x / 16 + y / 16) % 2 == 0;
                            break;
                        case 1:
                            bright = (x / 12) % 2 == 0;
                            break;
                        case 2:
                            bright = (y / 12) % 2 == 0;
                            break;
                        default:
                            bright = ((x + y) / 16) % 2 == 0;
                            break;
                        }
                        const float shade = bright ? 1.0f : 0.30f;
                        auto* pixel = image.data() + (y * size + x) * 4;
                        pixel[0] = static_cast<uint8_t>(palette[index].r * shade * 255.0f);
                        pixel[1] = static_cast<uint8_t>(palette[index].g * shade * 255.0f);
                        pixel[2] = static_cast<uint8_t>(palette[index].b * shade * 255.0f);
                        pixel[3] = 255;
                    }
                }
                EX_ASSIGN(_textures[index],
                          pixels(size, size, VK_FORMAT_R8G8B8A8_UNORM, image.data(), image.size()));
            }
            return {};
        }

        static constexpr int textureCount = 4;
        Mesh _vertexArray;

        std::array<Texture*, textureCount> _textures{};
        float _animationTime{};

        int _firstTexture{};
        bool _available{};
        bool _useBindless{};
        bool _animate{true};
    };
} // namespace Eugenix::Vulkan::Tutorial
