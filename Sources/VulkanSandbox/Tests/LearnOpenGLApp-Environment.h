#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{
    namespace LearnEnvironmentData
    {
        struct Vertex
        {
            glm::vec3 position, normal;
        };
    } // namespace LearnEnvironmentData

    class LearnOpenGLEnvironmentApp final : public RasterLesson
    {
      public:
        LearnOpenGLEnvironmentApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) BackgroundParams
        {
            alignas(16) glm::mat4 inverseProjection{};
            alignas(16) glm::mat4 inverseView{};
        };
        Pass<BackgroundParams> _background{{"Environment_background.vert", "Environment_background.frag"}};
        struct alignas(16) ObjectParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 cameraPosition{};
            alignas(16) int mode{};
            alignas(16) float ior{};
        };
        Pass<ObjectParams> _object{{"Environment_object.vert", "Environment_object.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createSphere());
            EX_TRY(createEnvironment());
            return {};
        }
        void update(float dt) override
        {
            _camera.keyControl(getKeys(), dt);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
        }
        Result<> drawSample() override
        {

            const auto view = _camera.CalculateViewMatrix();
            const auto proj =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f);

            clearColor(0, 0, 0, 1);
            start();
            _background.inputs.textures[0] = _object.inputs.textures[0] = _environment;
            _background.program.useDepth = false;
            use(_background);
            _background.params.inverseView = glm::inverse(view);
            _background.params.inverseProjection = glm::inverse(proj);
            select(_screenVao);
            EX_TRY(vertices(3));
            use(_object);
            _object.params.viewProjection = proj * view;
            _object.params.cameraPosition = _camera.getCameraPosition();
            _object.params.mode = _mode;
            _object.params.ior = _ior;
            select(_vao);
            EX_TRY(indexed(_count));

            end();
            return {};
        }
        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(340, 150), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: environment mapping");
            const char* modes[] = {"Reflection", "Refraction"};
            ImGui::Combo("Mode", &_mode, modes, IM_ARRAYSIZE(modes));
            ImGui::SliderFloat("Refractive index", &_ior, 1.0f, 2.5f, "%.2f");
            ImGui::TextUnformatted("WASD/Q,E: move; RMB: look");
            ImGui::End();
            return {};
        }

      private:
        Result<> createEnvironment()
        {

            constexpr int size = 64;
            const std::array<std::array<uint8_t, 3>, 6> colors = {{{{235, 80, 65}},
                                                                   {{60, 170, 230}},
                                                                   {{100, 190, 250}},
                                                                   {{120, 95, 65}},
                                                                   {{230, 185, 55}},
                                                                   {{110, 210, 120}}}};
            std::vector<uint8_t> images(size * size * 4 * 6);
            for (size_t face = 0; face < 6; ++face)
            {

                for (int y = 0; y < size; ++y)
                    for (int x = 0; x < size; ++x)
                    {
                        float shade = ((x / 8 + y / 8) % 2) ? 1.0f : 0.45f;
                        auto* p = images.data() + face * size * size * 4 + (y * size + x) * 4;
                        for (int c = 0; c < 3; ++c)
                            p[c] = uint8_t(colors[face][c] * shade);
                        p[3] = 255;
                    }
            }
            EX_ASSIGN(_environment, texture({size, size}, VK_FORMAT_R8G8B8A8_UNORM, 6));
            EX_TRY(queueUpload(_environment, images.data(), images.size()));
            return {};
        }
        Result<> createSphere()
        {
            using LearnEnvironmentData::Vertex;
            constexpr int rings = 32, segments = 48;
            constexpr float pi = 3.14159265358979323846f;
            std::vector<Vertex> vertices;
            std::vector<uint32_t> indices;
            for (int y = 0; y <= rings; ++y)
                for (int x = 0; x <= segments; ++x)
                {
                    float theta = pi * float(y) / rings, phi = 2 * pi * float(x) / segments;
                    glm::vec3 n(std::sin(theta) * std::cos(phi), std::cos(theta),
                                std::sin(theta) * std::sin(phi));
                    vertices.push_back({n * 1.35f, n});
                }
            for (int y = 0; y < rings; ++y)
                for (int x = 0; x < segments; ++x)
                {
                    uint32_t a = uint32_t(y * (segments + 1) + x), b = a + segments + 1;
                    indices.insert(indices.end(), {a, a + 1, b, a + 1, b + 1, b});
                }
            _count = static_cast<uint32_t>(indices.size());
            EX_ASSIGN(_vertices, upload(vertices));
            EX_ASSIGN(_indices, upload(indices));
            EX_TRY(_vao.vertices(0, _vertices, sizeof(Vertex)));
            _vao.indices = _indices;
            _vao.attribute(0, 3, offsetof(Vertex, position));
            _vao.attribute(1, 3, offsetof(Vertex, normal));
            return {};
        }
        Camera _camera{glm::vec3(0, 0, 6), glm::vec3(0, 1, 0), -90, 0, 3.0f, 0.12f};
        Texture* _environment{};
        Buffer *_vertices{}, *_indices{};
        Mesh _vao, _screenVao;

        uint32_t _count{};
        int _mode{};
        float _ior{1.52f};
    };
} // namespace Eugenix::Vulkan::Tutorial
