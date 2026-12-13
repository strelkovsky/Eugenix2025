#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{
    namespace InstancingTutorial
    {
        struct Vertex
        {
            glm::vec3 position;
            glm::vec3 normal;
        };
    } // namespace InstancingTutorial

    class OGLDevInstancingApp final : public RasterLesson
    {
      public:
        OGLDevInstancingApp(const char* title, int frames) : RasterLesson(title, frames)
        {
            maxDraws = maxGridSide * maxGridSide + 8;
        }

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::mat4 singleWorld{};
            alignas(16) int instanced{};
            alignas(16) int singleIndex{};
        };
        Pass<ProgramParams> _program{{"Instancing.vert", "Instancing.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createGeometry());
            _program.program.cull = VK_CULL_MODE_BACK_BIT;

            clearColor(0.08f, 0.11f, 0.16f, 1.0f);
            return {};
        }

        void update(float deltaTime) override
        {
            if (!ImGui::GetIO().WantCaptureKeyboard)
            {
                if (ImGui::IsKeyPressed(ImGuiKey_I, false))
                    _instanced = !_instanced;
            }
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_animate)
                _time += deltaTime;
            const int count = _gridSide * _gridSide;
            _matrices.resize(count);
            for (int i = 0; i < count; ++i)
            {
                const int x = i % _gridSide, z = i / _gridSide;
                const float center = float(_gridSide - 1) * 0.5f;
                const float phase = _time + float(i) * 0.16f;
                const glm::vec3 position{(float(x) - center) * _spacing, 0.35f * std::sin(phase),
                                         (float(z) - center) * _spacing};
                const auto translation = glm::translate(glm::mat4(1.0f), position);
                const auto rotation = glm::rotate(glm::mat4(1.0f), phase * 0.4f, glm::vec3(0, 1, 0));
                _matrices[i] = glm::scale(translation * rotation, glm::vec3(0.38f));
            }
        }

        Result<> drawSample() override
        {

            start();
            const auto viewProjection =
                perspectiveNO(glm::radians(50.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();
            use(_program);
            _program.params.viewProjection = viewProjection;
            _program.params.instanced = _instanced ? 1 : 0;
            select(_vao);

            if (_instanced)
                EX_TRY(_instanceBuffer->write(_matrices.data(), _matrices.size() * sizeof(glm::mat4)));

            const auto start = std::chrono::steady_clock::now();
            if (_instanced)
            {
                EX_TRY(indexed(_indexCount, static_cast<uint32_t>(_matrices.size())));
                _drawCalls = 1;
            }
            else
            {
                for (size_t i = 0; i < _matrices.size(); ++i)
                {
                    _program.params.singleWorld = _matrices[i];
                    _program.params.singleIndex = static_cast<int>(i);
                    EX_TRY(indexed(_indexCount));
                }
                _drawCalls = static_cast<uint32_t>(_matrices.size());
            }
            _submissionMs =
                std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(430, 225), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 33: Instanced Rendering");
            ImGui::Checkbox("Use instanced draw", &_instanced);
            ImGui::SliderInt("Grid side", &_gridSide, 1, maxGridSide);
            ImGui::Checkbox("Animate objects", &_animate);
            ImGui::Text("Instances: %zu   Draw calls: %u", _matrices.size(), _drawCalls);
            ImGui::Text("CPU draw submission: %.3f ms", _submissionMs);
            ImGui::TextWrapped(
                "Submission timing excludes matrix generation, buffer upload and GPU execution.");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look. I: switch mode.");
            ImGui::End();
            return {};
        }

      private:
        Result<> createGeometry()
        {

            using InstancingTutorial::Vertex;
            const std::array<glm::vec3, 6> normals = {
                {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}};
            const std::array<glm::vec3, 6> tangents = {
                {{0, 1, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 1}, {1, 0, 0}, {1, 0, 0}}};
            std::vector<Vertex> vertices;
            std::vector<uint32_t> indices;
            for (size_t face = 0; face < normals.size(); ++face)
            {
                const auto n = normals[face], u = tangents[face], v = glm::cross(n, u);
                const std::array<glm::vec3, 4> corners = {n - u - v, n + u - v, n + u + v, n - u + v};
                const auto first = static_cast<uint32_t>(vertices.size());
                for (const auto& p : corners)
                    vertices.push_back({p, n});
                indices.insert(indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
            }
            _indexCount = static_cast<uint32_t>(indices.size());
            EX_ASSIGN(_vertexBuffer, upload(vertices));
            EX_ASSIGN(_indexBuffer, upload(indices));

            EX_ASSIGN(_instanceBuffer, storage(sizeof(glm::mat4) * maxGridSide * maxGridSide, nullptr));

            EX_TRY(_vao.vertices(0, _vertexBuffer, sizeof(Vertex)));
            EX_TRY(_vao.vertices(1, _instanceBuffer, sizeof(glm::mat4)));
            _vao.indices = _indexBuffer;
            _vao.attribute(0, 3, offsetof(Vertex, position), 0);
            _vao.attribute(1, 3, offsetof(Vertex, normal), 0);
            for (uint32_t column = 0; column < 4; ++column)
                _vao.attribute(2 + column, 4, static_cast<uint32_t>(column * sizeof(glm::vec4)), 1);
            _vao.layout.instanced[1] = true;
            return {};
        }

        static constexpr int maxGridSide = 30;
        Camera _camera{glm::vec3(0, 12, 22), glm::vec3(0, 1, 0), -90.0f, -28.0f, 8.0f, 0.12f};
        Buffer *_vertexBuffer{}, *_indexBuffer{}, *_instanceBuffer{};
        Mesh _vao;

        std::vector<glm::mat4> _matrices;
        uint32_t _indexCount{}, _drawCalls{};
        int _gridSide{12};
        float _spacing{1.25f}, _time{}, _submissionMs{};
        bool _instanced{true}, _animate{true};
    };
} // namespace Eugenix::Vulkan::Tutorial
