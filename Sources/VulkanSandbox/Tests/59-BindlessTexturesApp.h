#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/UI/OGLDev/Materials.h"
#include "SandboxCommon/Imaging/Patterns.h"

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
            _available = _settings.useBindless = _config.vulkan.descriptorIndexing;
            return {};
        }

        void update(float deltaTime) override
        {
            if (_settings.animate)
            {
                _animationTime += deltaTime;
                if (_animationTime >= 0.75f)
                {
                    _animationTime = std::fmod(_animationTime, 0.75f);
                    _settings.firstTexture = (_settings.firstTexture + 1) % textureCount;
                }
            }
        }

        Result<> drawSample() override
        {

            clearColor(0.06f, 0.08f, 0.12f, 1.0f);
            start();

            const bool bindless = _available && _settings.useBindless;
            if (bindless)
                bindings.table = _textures;
            const float aspect = float(width()) / float(height());
            const float halfWidth = 0.22f;
            const glm::vec2 halfSize(halfWidth, halfWidth * aspect);
            select(_vertexArray);
            for (int i = 0; i < textureCount; ++i)
            {
                const int index = (_settings.firstTexture + i) % textureCount;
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
            Sandbox::UI::DrawBindlessTextures(_settings, textureCount, _available, "Use descriptor array",
                                              "Sampled image array indexing unavailable");
            return {};
        }

      private:
        Result<> createTextures()
        {
            for (int index = 0; index < textureCount; ++index)
            {
                const auto image = Sandbox::Patterns::BindlessTile(index);
                EX_ASSIGN(_textures[index], pixels(image, VK_FORMAT_R8G8B8A8_UNORM));
            }
            return {};
        }

        static constexpr int textureCount = Sandbox::Patterns::BindlessCount;
        Mesh _vertexArray;

        std::array<Texture*, textureCount> _textures{};
        float _animationTime{};

        Sandbox::UI::BindlessTexturesSettings _settings;
        bool _available{};
    };
} // namespace Eugenix::Vulkan::Tutorial
