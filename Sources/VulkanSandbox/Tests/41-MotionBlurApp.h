#pragma once
#include "Tutorials/RasterLesson.h"
#include <random>
namespace Eugenix::Vulkan::Tutorial
{
    namespace MotionBlur41
    {
        struct Vertex
        {
            glm::vec3 position;
            glm::vec2 uv;
            float weight;
        };
    } // namespace MotionBlur41

    class OGLDevMotionBlur41App final : public RasterLesson
    {
      public:
        OGLDevMotionBlur41App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) SceneParams
        {
            alignas(16) glm::mat4 currentMVP{};
            alignas(16) glm::mat4 previousMVP{};
            alignas(16) glm::mat4 bone{};
            alignas(16) glm::mat4 previousBone{};
            alignas(16) glm::vec3 tint{};
        };
        Pass<SceneParams> _scene{{"MotionBlur_scene.vert", "MotionBlur_scene.frag"}};
        struct alignas(16) ScreenParams
        {
            alignas(16) float strength{};
            alignas(16) float frameScale{};
            alignas(16) int mode{};
        };
        Pass<ScreenParams> _screen{{"MotionBlur_screen.vert", "MotionBlur_screen.frag"}};
        Texture *_sceneColor{}, *_velocity{};
        Result<> resizeSample() override
        {
            _historyValid = false;
            EX_ASSIGN(_sceneColor, texture(extent));
            EX_ASSIGN(_velocity, texture(extent, VK_FORMAT_R16G16_SFLOAT));
            _velocity->nearest = true;
            return {};
        }

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createMesh());
            return {};
        }
        void update(float dt) override
        {
            _camera.keyControl(getKeys(), dt);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            _frameTime = dt;
            if (_animate)
                _time += dt;
        }

        Result<> drawSample() override
        {

            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();
            const auto model = glm::translate(glm::mat4(1), glm::vec3(0, 0.8f * std::sin(_time * 2.0f), 0));
            const auto bone = glm::rotate(glm::mat4(1), 0.9f * std::sin(_time * 3.2f), glm::vec3(0, 0, 1));
            const auto currentMVP = viewProjection * model;
            if (!_historyValid)
            {
                _previousMVP = currentMVP;
                _previousBone = bone;
                _previousViewProjection = viewProjection;
            }
            begin({_sceneColor, _velocity}, depth);

            clearAttachment(0, {{0.025f, 0.035f, 0.055f, 1.f}}, extent);
            use(_scene);
            select(_vao);

            const auto wall = glm::translate(glm::mat4(1), glm::vec3(0, 0, -1.5f)) *
                              glm::scale(glm::mat4(1), glm::vec3(1.7f, 3.8f, 1));
            _scene.params.currentMVP = viewProjection * wall;
            _scene.params.previousMVP = _previousViewProjection * wall;
            _scene.params.bone = glm::mat4(1);
            _scene.params.previousBone = glm::mat4(1);
            _scene.params.tint = glm::vec3(0.12f, 0.17f, 0.23f);
            EX_TRY(indexed(_indexCount));
            _scene.params.currentMVP = currentMVP;
            _scene.params.previousMVP = _previousMVP;
            _scene.params.bone = bone;
            _scene.params.previousBone = _previousBone;
            _scene.params.tint = glm::vec3(0.92f, 0.42f, 0.08f);
            EX_TRY(indexed(_indexCount));
            _previousMVP = currentMVP;
            _previousBone = bone;
            _previousViewProjection = viewProjection;
            _historyValid = true;
            end();
            sample(_sceneColor);
            sample(_velocity);
            start(false);
            use(_screen);
            _screen.params.mode = _mode;
            _screen.params.strength = _strength;

            _screen.params.frameScale =
                _frameTime > 0.0001f ? std::min(4.0f, 1.0f / (60.0f * _frameTime)) : 0.0f;
            bindings.textures[0] = _sceneColor;
            bindings.textures[1] = _velocity;
            select(_screenVao);
            EX_TRY(vertices(3));

            end();
            return {};
        }
        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(400, 190), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 41: object motion blur");
            const char* modes[] = {"Motion blur", "Original color", "Motion vectors"};
            ImGui::Combo("View", &_mode, modes, IM_ARRAYSIZE(modes));
            ImGui::SliderFloat("Blur strength", &_strength, 0.0f, 4.0f);
            ImGui::Checkbox("Animate object and bones", &_animate);
            ImGui::TextUnformatted("Velocity: red = X, green = Y, gray = zero.");
            ImGui::TextUnformatted("WASD/Q,E: move; RMB: look.");
            ImGui::End();
            return {};
        }

      private:
        Result<> createMesh()
        {

            std::vector<MotionBlur41::Vertex> vertices;
            std::vector<uint32_t> indices;
            constexpr int segments = 64;
            for (int i = 0; i <= segments; ++i)
            {
                const float u = float(i) / segments, x = -2.0f + 4.0f * u;
                const float weight = std::clamp((x + 0.25f) / 0.5f, 0.0f, 1.0f);
                vertices.push_back({{x, -0.45f, 0}, {u, 0}, weight});
                vertices.push_back({{x, 0.45f, 0}, {u, 1}, weight});
            }
            for (int i = 0; i < segments; ++i)
            {
                const uint32_t a = uint32_t(i * 2);
                indices.insert(indices.end(), {a, a + 2, a + 1, a + 1, a + 2, a + 3});
            }
            _indexCount = static_cast<uint32_t>(indices.size());
            EX_ASSIGN(_vertices, upload(vertices));
            EX_ASSIGN(_indices, upload(indices));
            EX_TRY(_vao.vertices(0, _vertices, sizeof(MotionBlur41::Vertex)));
            _vao.indices = _indices;
            _vao.attribute(0, 3, offsetof(MotionBlur41::Vertex, position));
            _vao.attribute(1, 2, offsetof(MotionBlur41::Vertex, uv));
            _vao.attribute(2, 1, offsetof(MotionBlur41::Vertex, weight));
            return {};
        }
        Camera _camera{glm::vec3(0, 0, 7), glm::vec3(0, 1, 0), -90, 0, 4.0f, 0.12f};

        Buffer *_vertices{}, *_indices{};
        Mesh _vao, _screenVao;

        glm::mat4 _previousMVP{1}, _previousBone{1}, _previousViewProjection{1};
        uint32_t _indexCount{};
        float _time{}, _frameTime{1.0f / 60.0f}, _strength{2.0f};
        int _mode{};
        bool _animate{true}, _historyValid{};
    };
} // namespace Eugenix::Vulkan::Tutorial
