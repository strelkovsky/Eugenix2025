#pragma once
#include "Tutorials/RasterLesson.h"
#include <random>
namespace Eugenix::Vulkan::Tutorial
{

    class OGLDevComputeCloth61App final : public RasterLesson
    {
      public:
        OGLDevComputeCloth61App(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.vulkan.features.fillModeNonSolid = true;
        }

      private:
        struct alignas(16) RenderProgramParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) int gridSize{};
            alignas(16) int wireframePass{};
        };
        Pass<RenderProgramParams> _renderProgram{
            {"ComputeCloth_renderProgram.vert", "ComputeCloth_renderProgram.frag"}};
        struct alignas(16) SimulationProgramParams
        {
            alignas(16) int gridSize{};
            alignas(16) float restLength{};
            alignas(16) float deltaTime{};
            alignas(16) float stiffness{};
            alignas(16) float damping{};
            alignas(16) float wind{};
        };
        Kernel<SimulationProgramParams> _simulationProgram{"ComputeCloth_simulationProgram.comp"};
        struct alignas(16) NormalProgramParams
        {
            alignas(16) int gridSize{};
        };
        Kernel<NormalProgramParams> _normalProgram{"ComputeCloth_normalProgram.comp"};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createBuffers());
            EX_TRY(resetCloth());
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (!_paused)
            {
                _accumulator += std::clamp(deltaTime, 0.0f, fixedStep * maxSteps);
            }
        }

        Result<> drawSample() override
        {

            int steps = 0;
            while (!_paused && _accumulator >= fixedStep && steps < maxSteps)
            {
                const int next = 1 - _current;
                bindings.vertices = _positions[_current];
                bindings.instances = _positions[next];
                bindings.extra = _velocities[_current];
                bindings.auxiliary = _velocities[next];

                _simulationProgram.params.gridSize = gridSize;
                _simulationProgram.params.restLength = spacing;
                _simulationProgram.params.deltaTime = fixedStep;
                _simulationProgram.params.stiffness = _stiffness;
                _simulationProgram.params.damping = _damping;
                _simulationProgram.params.wind = _wind * (0.65f + 0.35f * std::sin(_time));
                EX_TRY(run(_simulationProgram, groups, groups));

                _current = next;
                _time += fixedStep;
                _accumulator -= fixedStep;
                ++steps;
            }

            bindings.vertices = _positions[_current];
            bindings.instances = _normals;

            _normalProgram.params.gridSize = gridSize;
            EX_TRY(run(_normalProgram, groups, groups));

            clearColor(0.06f, 0.08f, 0.12f, 1.0f);
            start();
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();
            use(_renderProgram);
            _renderProgram.params.viewProjection = viewProjection;
            _renderProgram.params.gridSize = gridSize;
            EX_TRY(_vertexArray.vertices(0, _positions[_current], sizeof(glm::vec4)));
            select(_vertexArray);

            _renderProgram.program.bias = true;

            _renderProgram.params.wireframePass = 0;
            EX_TRY(indexed(_indexCount));
            _renderProgram.program.bias = false;
            if (_wireframe)
            {

                _renderProgram.program.wire = true;
                _renderProgram.params.wireframePass = 1;
                EX_TRY(indexed(_indexCount));
                _renderProgram.program.wire = false;
            }

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(400.0f, 220.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 61: Compute cloth");
            ImGui::SetNextItemWidth(150.0f);
            ImGui::SliderFloat("Spring stiffness", &_stiffness, 500.0f, 2000.0f, "%.0f");
            ImGui::SetNextItemWidth(150.0f);
            ImGui::SliderFloat("Damping", &_damping, 0.2f, 1.5f, "%.2f");
            ImGui::SetNextItemWidth(150.0f);
            ImGui::SliderFloat("Wind force", &_wind, 0.0f, 1.0f, "%.2f");
            if (ImGui::Checkbox("Pause", &_paused))
            {
                _accumulator = 0.0f;
            }
            ImGui::SameLine();
            if (ImGui::Button("Reset"))
            {
                EX_TRY(waitForFrames());
                EX_TRY(resetCloth());
            }
            ImGui::Checkbox("Show triangles", &_wireframe);
            ImGui::TextUnformatted("Five points on the top edge are pinned.");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
            return {};
        }

      private:
        Result<> createBuffers()
        {

            constexpr size_t bytes = gridSize * gridSize * sizeof(glm::vec4);
            for (auto& buffer : _positions)
            {

                EX_ASSIGN(buffer, storage(bytes, nullptr));
            }
            for (auto& buffer : _velocities)
            {

                EX_ASSIGN(buffer, storage(bytes, nullptr));
            }

            EX_ASSIGN(_normals, storage(bytes, nullptr));

            std::vector<uint32_t> indices;
            indices.reserve((gridSize - 1) * (gridSize - 1) * 6);
            for (int y = 0; y < gridSize - 1; ++y)
            {
                for (int x = 0; x < gridSize - 1; ++x)
                {
                    const uint32_t a = static_cast<uint32_t>(y * gridSize + x);
                    const uint32_t b = a + gridSize;
                    indices.insert(indices.end(), {a, b, a + 1, a + 1, b, b + 1});
                }
            }
            _indexCount = static_cast<uint32_t>(indices.size());

            EX_ASSIGN(_indices, upload(indices));

            EX_TRY(_vertexArray.vertices(0, _positions[0], sizeof(glm::vec4)));
            EX_TRY(_vertexArray.vertices(1, _normals, sizeof(glm::vec4)));
            _vertexArray.indices = _indices;
            _vertexArray.attribute(0, 4, 0, 0);
            _vertexArray.attribute(1, 4, 0, 1);
            return {};
        }

        Result<> resetCloth()
        {
            std::vector<glm::vec4> positions(gridSize * gridSize);
            const std::vector<glm::vec4> velocities(gridSize * gridSize, glm::vec4(0.0f));
            for (int y = 0; y < gridSize; ++y)
            {
                for (int x = 0; x < gridSize; ++x)
                {
                    const float u = float(x) / (gridSize - 1);
                    const float v = float(y) / (gridSize - 1);
                    const float z = 0.2f * std::sin(u * 3.14159265f) * std::sin(v * 3.14159265f);
                    positions[y * gridSize + x] =
                        glm::vec4((u - 0.5f) * clothSize, 2.2f - v * clothSize, z, 1.0f);
                }
            }

            for (auto& buffer : _positions)
            {
                EX_TRY(buffer->write(positions.data(), positions.size() * sizeof(positions[0])));
            }
            for (auto& buffer : _velocities)
            {
                EX_TRY(buffer->write(velocities.data(), velocities.size() * sizeof(velocities[0])));
            }
            _current = 0;
            _time = 0.0f;
            _accumulator = 0.0f;
            return {};
        }

        static constexpr int gridSize = 32;
        static constexpr int groups = (gridSize + 7) / 8;
        static constexpr float clothSize = 4.5f;
        static constexpr float spacing = clothSize / (gridSize - 1);
        static constexpr float fixedStep = 1.0f / 1200.0f;
        static constexpr int maxSteps = 40;

        Camera _camera{glm::vec3(0.0f, -0.5f, 12.5f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, 0.0f, 4.0f, 0.12f};
        std::array<Buffer*, 2> _positions;
        std::array<Buffer*, 2> _velocities;
        Buffer* _normals{};
        Buffer* _indices{};
        Mesh _vertexArray;

        uint32_t _indexCount{};
        int _current{};
        float _time{};
        float _accumulator{};
        float _stiffness{1000.0f};
        float _damping{0.6f};
        float _wind{0.35f};
        bool _paused{};
        bool _wireframe{};
    };
} // namespace Eugenix::Vulkan::Tutorial
