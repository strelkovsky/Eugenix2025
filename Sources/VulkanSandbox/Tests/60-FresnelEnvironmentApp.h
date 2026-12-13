#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{
    namespace FresnelTutorial
    {
        struct Vertex
        {
            glm::vec3 position;
            glm::vec3 normal;
        };
    } // namespace FresnelTutorial

    class OGLDevFresnel60App final : public RasterLesson
    {
      public:
        OGLDevFresnel60App(const char* title, int frames) : RasterLesson(title, frames)
        {
            _backgroundProgram.program.useDepth = false;
        }

      private:
        struct alignas(16) BackgroundProgramParams
        {
            alignas(16) glm::mat4 inverseProjection{};
            alignas(16) glm::mat4 inverseView{};
        };
        Pass<BackgroundProgramParams> _backgroundProgram{
            {"FresnelEnvironment_backgroundProgram.vert", "FresnelEnvironment_backgroundProgram.frag"}};
        struct alignas(16) ObjectProgramParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::mat4 model{};
            alignas(16) glm::vec3 cameraPosition{};
            alignas(16) float ior{};
            alignas(16) int displayMode{};
        };
        Pass<ObjectProgramParams> _objectProgram{
            {"FresnelEnvironment_objectProgram.vert", "FresnelEnvironment_objectProgram.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createSphere());
            EX_TRY(createEnvironment());
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
        }

        Result<> drawSample() override
        {

            clearColor(0.0f, 0.0f, 0.0f, 1.0f);
            start();

            const auto view = _camera.CalculateViewMatrix();
            const auto projection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f);
            bindings.textures[0] = _environment;

            use(_backgroundProgram);

            _backgroundProgram.params.inverseProjection = glm::inverse(projection);
            _backgroundProgram.params.inverseView = glm::inverse(view);
            select(_screenArray);
            EX_TRY(vertices(3));

            use(_objectProgram);
            _objectProgram.params.viewProjection = projection * view;
            _objectProgram.params.model = glm::mat4(1.0f);
            _objectProgram.params.cameraPosition = _camera.getCameraPosition();

            _objectProgram.params.ior = _ior;
            _objectProgram.params.displayMode = _displayMode;
            select(_sphereArray);
            EX_TRY(indexed(_indexCount));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(405.0f, 190.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 60: Fresnel");
            const char* modes[] = {"Fresnel mix", "Reflection", "Refraction", "Fresnel factor"};
            ImGui::SetNextItemWidth(160.0f);
            ImGui::Combo("Display", &_displayMode, modes, IM_ARRAYSIZE(modes));
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Material IOR", &_ior, 1.0f, 2.5f, "%.2f");
            const float ratio = (1.0f - _ior) / (1.0f + _ior);
            ImGui::Text("Normal-incidence reflectance F0: %.3f", ratio * ratio);
            ImGui::TextUnformatted("White = reflection, black = refraction.");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
            return {};
        }

      private:
        Result<> createSphere()
        {

            constexpr int rings = 48;
            constexpr int segments = 64;
            constexpr float pi = 3.14159265358979323846f;
            std::vector<FresnelTutorial::Vertex> vertices;
            std::vector<uint32_t> indices;
            for (int y = 0; y <= rings; ++y)
            {
                for (int x = 0; x <= segments; ++x)
                {
                    const float theta = pi * float(y) / rings;
                    const float phi = 2.0f * pi * float(x) / segments;
                    const glm::vec3 normal(std::sin(theta) * std::cos(phi), std::cos(theta),
                                           std::sin(theta) * std::sin(phi));
                    vertices.push_back({normal * 1.6f, normal});
                }
            }
            for (int y = 0; y < rings; ++y)
            {
                for (int x = 0; x < segments; ++x)
                {
                    const uint32_t a = static_cast<uint32_t>(y * (segments + 1) + x);
                    const uint32_t b = a + segments + 1;
                    indices.insert(indices.end(), {a, a + 1, b, a + 1, b + 1, b});
                }
            }
            _indexCount = static_cast<uint32_t>(indices.size());

            EX_ASSIGN(_vertices, upload(vertices));

            EX_ASSIGN(_indices, upload(indices));

            EX_TRY(_sphereArray.vertices(0, _vertices, sizeof(FresnelTutorial::Vertex)));
            _sphereArray.indices = _indices;
            _sphereArray.attribute(0, 3, offsetof(FresnelTutorial::Vertex, position));
            _sphereArray.attribute(1, 3, offsetof(FresnelTutorial::Vertex, normal));
            return {};
        }

        Result<> createEnvironment()
        {
            constexpr int size = 128;
            std::vector<uint8_t> data(6 * size * size * 4);
            for (int face = 0; face < 6; ++face)
            {

                for (int y = 0; y < size; ++y)
                {
                    const float t = 2.0f * (float(y) + 0.5f) / size - 1.0f;
                    for (int x = 0; x < size; ++x)
                    {
                        const float s = 2.0f * (float(x) + 0.5f) / size - 1.0f;
                        const auto direction = faceDirection(face, s, t);
                        const float longitude = std::atan2(direction.z, direction.x);
                        const float latitude = std::asin(std::clamp(direction.y, -1.0f, 1.0f));
                        const float band =
                            0.35f + 0.65f * std::pow(0.5f + 0.5f * std::cos(longitude * 8.0f), 5.0f);
                        const float rings =
                            0.65f + 0.35f * std::pow(0.5f + 0.5f * std::cos(latitude * 10.0f), 5.0f);
                        const glm::vec3 gradient = glm::vec3(0.5f) + 0.5f * direction;
                        const glm::vec3 tint = glm::vec3(0.22f, 0.25f, 0.35f) + gradient * 0.65f;
                        const glm::vec3 color = tint * band * rings;
                        auto* pixel = data.data() + face * size * size * 4 + (y * size + x) * 4;
                        pixel[0] = static_cast<uint8_t>(std::clamp(color.r, 0.0f, 1.0f) * 255.0f);
                        pixel[1] = static_cast<uint8_t>(std::clamp(color.g, 0.0f, 1.0f) * 255.0f);
                        pixel[2] = static_cast<uint8_t>(std::clamp(color.b, 0.0f, 1.0f) * 255.0f);
                        pixel[3] = 255;
                    }
                }
            }

            EX_ASSIGN(_environment, texture({size, size}, VK_FORMAT_R8G8B8A8_UNORM, 6));
            EX_TRY(queueUpload(_environment, data.data(), data.size()));
            return {};
        }

        Camera _camera{glm::vec3(0.0f, 0.0f, 6.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, 0.0f, 3.0f, 0.12f};
        Mesh _sphereArray;
        Mesh _screenArray;
        Buffer* _vertices{};
        Buffer* _indices{};
        Texture* _environment{};

        uint32_t _indexCount{};
        float _ior{1.52f};
        int _displayMode{};
    };
} // namespace Eugenix::Vulkan::Tutorial
