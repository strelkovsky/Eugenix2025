#pragma once
#include "Tutorials/RasterLesson.h"
#include <random>
namespace Eugenix::Vulkan::Tutorial
{
    namespace IndirectRenderingTutorial
    {
        struct DrawCommand
        {
            uint32_t count;
            uint32_t instanceCount;
            uint32_t firstIndex;
            int32_t baseVertex;
            uint32_t baseInstance;
        };
        struct alignas(16) ObjectData
        {
            glm::mat4 model;
            glm::vec4 color;
        };
    } // namespace IndirectRenderingTutorial
    class OGLDevIndirectRendering58App final : public RasterLesson
    {
      public:
        OGLDevIndirectRendering58App(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.vulkan.features.multiDrawIndirect = true;
            _config.vulkan.drawParameters = true;
        }

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) int useIndirect{};
            alignas(16) int directObjectIndex{};
        };
        Pass<ProgramParams> _program{{"IndirectRendering.vert", "IndirectRendering.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createGeometry());
            EX_TRY(createDrawCommands());
            updateObjects();
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_animate)
            {
                _time += deltaTime;
            }
            updateObjects();
        }

        Result<> drawSample() override
        {

            clearColor(0.06f, 0.08f, 0.12f, 1.0f);
            start();

            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();

            EX_TRY(_objects->write(_objectData.data(), sizeof(_objectData)));
            bindings.vertices = _objects;
            use(_program);
            _program.params.viewProjection = viewProjection;
            _program.params.useIndirect = _indirect ? 1 : 0;
            select(_vertexArray);

            if (_indirect)
            {

                EX_TRY(bindDraw());
                vkCmdDrawIndexedIndirect(cmd, _drawCommands->handle(), 0, _drawCount,
                                         sizeof(VkDrawIndexedIndirectCommand));
                ++_stats.drawCalls;
                for (int i = 0; i < _drawCount; ++i)
                    _stats.geometry(_commands[i].count, _commands[i].instanceCount,
                                    _program.program.inputTopology());
            }
            else
            {
                for (int i = 0; i < _drawCount; ++i)
                {
                    const auto& command = _commands[i];

                    _program.params.directObjectIndex = i;
                    EX_TRY(indexed(command.count, 1, command.firstIndex, command.baseVertex));
                }
            }

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(405.0f, 180.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 58: Indirect rendering");
            ImGui::Checkbox("Multi-draw indirect", &_indirect);
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderInt("Objects", &_drawCount, 1, maxDraws);
            ImGui::Checkbox("Animate", &_animate);
            ImGui::Text("Draw commands: %d", _drawCount);
            ImGui::Text("Draw API calls: %d", _indirect ? 1 : _drawCount);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
            return {};
        }

      private:
        Result<> createGeometry()
        {

            const std::array<glm::vec3, 13> vertices = {{{-0.5f, -0.5f, -0.5f},
                                                         {0.5f, -0.5f, -0.5f},
                                                         {0.5f, 0.5f, -0.5f},
                                                         {-0.5f, 0.5f, -0.5f},
                                                         {-0.5f, -0.5f, 0.5f},
                                                         {0.5f, -0.5f, 0.5f},
                                                         {0.5f, 0.5f, 0.5f},
                                                         {-0.5f, 0.5f, 0.5f},
                                                         {-0.6f, -0.5f, -0.6f},
                                                         {0.6f, -0.5f, -0.6f},
                                                         {0.6f, -0.5f, 0.6f},
                                                         {-0.6f, -0.5f, 0.6f},
                                                         {0.0f, 0.7f, 0.0f}}};
            const std::array<uint32_t, 54> indices = {{0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7, 0, 4, 7, 0, 7, 3,
                                                       1, 2, 6, 1, 6, 5, 3, 7, 6, 3, 6, 2, 0, 1, 5, 0, 5, 4,
                                                       0, 2, 1, 0, 3, 2, 0, 1, 4, 1, 2, 4, 2, 3, 4, 3, 0, 4}};

            EX_ASSIGN(_vertices, storage(sizeof(vertices), vertices.data()));

            EX_ASSIGN(_indices, storage(sizeof(indices), indices.data()));

            EX_TRY(_vertexArray.vertices(0, _vertices, sizeof(glm::vec3)));
            _vertexArray.indices = _indices;
            _vertexArray.attribute(0, 3, 0);
            return {};
        }

        Result<> createDrawCommands()
        {
            for (int i = 0; i < maxDraws; ++i)
            {
                const bool pyramid = (i % 2) != 0;
                _commands[i] = pyramid ? IndirectRenderingTutorial::DrawCommand{18, 1, 36, 8, 0}
                                       : IndirectRenderingTutorial::DrawCommand{36, 1, 0, 0, 0};
            }

            EX_ASSIGN(_drawCommands, storage(sizeof(_commands), _commands.data()));

            EX_ASSIGN(_objects, frameStorage(sizeof(_objectData)));
            return {};
        }

        void updateObjects()
        {
            const std::array<glm::vec4, 4> palette = {{{0.24f, 0.62f, 0.92f, 1.0f},
                                                       {0.95f, 0.51f, 0.20f, 1.0f},
                                                       {0.38f, 0.78f, 0.45f, 1.0f},
                                                       {0.77f, 0.45f, 0.80f, 1.0f}}};
            for (int i = 0; i < maxDraws; ++i)
            {
                const int x = i % gridSide;
                const int z = i / gridSide;
                const float phase = _time * 0.7f + float(i) * 0.17f;
                const glm::vec3 position((float(x) - 4.5f) * 1.8f, 0.25f * std::sin(phase),
                                         (float(z) - 4.5f) * 1.8f);
                _objectData[i].model =
                    glm::translate(glm::mat4(1.0f), position) *
                    glm::rotate(glm::mat4(1.0f), phase * 0.5f, glm::vec3(0.0f, 1.0f, 0.0f));
                _objectData[i].color = palette[(x + z) % palette.size()];
            }
        }

        static constexpr int gridSide = 10;
        static constexpr int maxDraws = gridSide * gridSide;

        Camera _camera{
            glm::vec3(0.0f, 13.0f, 23.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, -28.0f, 6.0f, 0.12f};
        Mesh _vertexArray;
        Buffer* _vertices{};
        Buffer* _indices{};
        Buffer* _objects{};
        Buffer* _drawCommands{};

        std::array<IndirectRenderingTutorial::DrawCommand, maxDraws> _commands{};
        std::array<IndirectRenderingTutorial::ObjectData, maxDraws> _objectData{};
        int _drawCount{maxDraws};
        float _time{};
        bool _indirect{true};
        bool _animate{true};
    };
} // namespace Eugenix::Vulkan::Tutorial
