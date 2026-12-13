#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{
    namespace LearnSkeletalData
    {
        struct Vertex
        {
            glm::vec3 position;
            glm::vec3 normal;
            float weight;
        };
    } // namespace LearnSkeletalData

    class LearnOpenGLSkeletalAnimationApp final : public RasterLesson
    {
      public:
        LearnOpenGLSkeletalAnimationApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::mat4 bones[2]{};
            alignas(16) int bindPose{};
            alignas(16) int viewWeights{};
        };
        Pass<ProgramParams> _program{{"SkeletalAnimation.vert", "SkeletalAnimation.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createMesh());
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_animate)
            {
                _time = std::fmod(_time + std::min(deltaTime, 0.1f) * _speed, 4.0f);
            }
        }

        Result<> drawSample() override
        {

            if (width() <= 0 || height() <= 0)
                return {};
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();
            const float blend = _time < 2.0f ? _time / 2.0f : (4.0f - _time) / 2.0f;
            const auto first = glm::angleAxis(glm::radians(-55.0f), glm::vec3(0, 0, 1));
            const auto second = glm::angleAxis(glm::radians(55.0f), glm::vec3(0, 0, 1));
            const auto joint = glm::mat4_cast(glm::slerp(first, second, blend));
            const auto root = glm::rotate(glm::mat4(1.0f), glm::radians(8.0f) * std::sin(_time * 1.570796f),
                                          glm::vec3(0, 0, 1));
            const auto child = root * glm::translate(glm::mat4(1.0f), glm::vec3(2, 0, 0)) * joint *
                               glm::translate(glm::mat4(1.0f), glm::vec3(-2, 0, 0));

            clearColor(0.025f, 0.035f, 0.055f, 1.0f);
            start();
            use(_program);
            _program.params.viewProjection = viewProjection;
            _program.params.bones[0] = root;
            _program.params.bones[1] = child;
            _program.params.bindPose = _bindPose;
            _program.params.viewWeights = _viewWeights;
            select(_array);
            EX_TRY(indexed(_indexCount));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(425, 190), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Skeletal Animation");
            ImGui::Checkbox("Animate", &_animate);
            ImGui::Checkbox("Bind pose", &_bindPose);
            ImGui::Checkbox("Show bone weights", &_viewWeights);
            ImGui::SliderFloat("Animation speed", &_speed, 0.0f, 2.0f);
            ImGui::SliderFloat("Clip time", &_time, 0.0f, 3.999f);
            ImGui::TextUnformatted("Blue: root bone; orange: child bone.");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
            return {};
        }

      private:
        Result<> createMesh()
        {
            using LearnSkeletalData::Vertex;
            constexpr int segments = 48;
            constexpr int sides = 24;
            constexpr float pi = 3.14159265359f;
            std::vector<Vertex> vertices;
            std::vector<uint32_t> indices;
            for (int x = 0; x <= segments; ++x)
            {
                const float position = 4.0f * float(x) / segments;
                const float t = std::clamp((position - 1.4f) / 1.2f, 0.0f, 1.0f);
                const float weight = t * t * (3.0f - 2.0f * t);
                for (int side = 0; side <= sides; ++side)
                {
                    const float angle = 2.0f * pi * float(side) / sides;
                    const glm::vec3 normal(0, std::cos(angle), std::sin(angle));
                    vertices.push_back({glm::vec3(position, 0, 0) + normal * 0.45f, normal, weight});
                }
            }
            for (int x = 0; x < segments; ++x)
            {
                for (int side = 0; side < sides; ++side)
                {
                    const uint32_t a = uint32_t(x * (sides + 1) + side);
                    const uint32_t b = a + sides + 1;
                    indices.insert(indices.end(), {a, b, a + 1, a + 1, b, b + 1});
                }
            }
            _indexCount = uint32_t(indices.size());

            EX_ASSIGN(_vertices, upload(vertices));

            EX_ASSIGN(_indices, upload(indices));

            EX_TRY(_array.vertices(0, _vertices, sizeof(Vertex)));
            _array.indices = _indices;
            _array.attribute(0, 3, offsetof(Vertex, position));
            _array.attribute(1, 3, offsetof(Vertex, normal));
            _array.attribute(2, 1, offsetof(Vertex, weight));
            return {};
        }

        Camera _camera{glm::vec3(2, 0, 8), glm::vec3(0, 1, 0), -90.0f, 0.0f, 4.0f, 0.12f};
        Buffer* _vertices{};
        Buffer* _indices{};
        Mesh _array;

        uint32_t _indexCount{};
        float _time{};
        float _speed{1.0f};
        bool _animate{true};
        bool _bindPose{};
        bool _viewWeights{true};
    };
} // namespace Eugenix::Vulkan::Tutorial
