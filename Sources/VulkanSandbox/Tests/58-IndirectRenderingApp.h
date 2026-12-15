#pragma once
#include "SandboxCommon/Simulation/Indirect.h"
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/UI/OGLDev/Geometry.h"
namespace Eugenix::Vulkan::Tutorial
{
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
            EX_TRY(createDrawBuffers());
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_settings.animate)
            {
                _time += deltaTime;
            }
        }

        Result<> drawSample() override
        {
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();

            _batch.Build(_camera.getCameraPosition(), _time, _settings.drawCount, &_stats.queue,
                         _settings.indirect,
                         {viewProjection, Math::Frustum::NearNO,
                          _stats.queue.frustumCulling, &_queueDebug});

            clearColor(0.06f, 0.08f, 0.12f, 1.0f);
            if (_batch.count == 0)
            {
                // Still clear the target when the entire grid leaves the frustum.
                start();
                end();
                return {};
            }

            EX_TRY(_objects->write(_batch.objects.data(), _batch.count * sizeof(_batch.objects[0])));
            if (_settings.indirect)
                EX_TRY(_drawCommands->write(_batch.commands.data(), _batch.count * sizeof(_batch.commands[0])));

            start();
            bindings.vertices = _objects;
            use(_program);
            _program.params.viewProjection = viewProjection;
            _program.params.useIndirect = _settings.indirect ? 1 : 0;
            select(_vertexArray);

            if (_settings.indirect)
            {
                EX_TRY(bindDraw());
                vkCmdDrawIndexedIndirect(cmd, _drawCommands->handle(), 0, _batch.count,
                                         sizeof(VkDrawIndexedIndirectCommand));
                ++_stats.drawCalls;
                for (int i = 0; i < _batch.count; ++i)
                    _stats.geometry(_batch.commands[i].count, _batch.commands[i].instanceCount,
                                    _program.program.inputTopology());
            }
            else
            {
                for (int i = 0; i < _batch.count; ++i)
                {
                    const auto& command = _batch.commands[i];

                    _program.params.directObjectIndex = i;
                    EX_TRY(indexed(command.count, 1, command.firstIndex, command.baseVertex));
                }
            }

            end();
            return {};
        }

        Result<> drawGui() override
        {
            Sandbox::UI::DrawIndirectRendering(_settings, maxDraws);
            return {};
        }

      private:
        Result<> createGeometry()
        {
            using Sandbox::Simulation::Indirect::vertices;
            using Sandbox::Simulation::Indirect::indices;
            EX_ASSIGN(_vertices, storage(sizeof(vertices), vertices.data()));

            EX_ASSIGN(_indices, storage(sizeof(indices), indices.data()));

            EX_TRY(_vertexArray.vertices(0, _vertices, sizeof(glm::vec3)));
            _vertexArray.indices = _indices;
            _vertexArray.attribute(0, 3, 0);
            return {};
        }

        Result<> createDrawBuffers()
        {
            EX_ASSIGN(_drawCommands, frameStorage(sizeof(_batch.commands)));
            EX_ASSIGN(_objects, frameStorage(sizeof(_batch.objects)));
            return {};
        }

        static constexpr int maxDraws = Sandbox::Simulation::Indirect::maxDraws;

        Camera _camera{
            glm::vec3(0.0f, 13.0f, 23.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, -28.0f, 6.0f, 0.12f};
        Mesh _vertexArray;
        Buffer* _vertices{};
        Buffer* _indices{};
        Buffer* _objects{};
        Buffer* _drawCommands{};

        Sandbox::Simulation::Indirect::DrawBatch _batch;
        Sandbox::UI::IndirectRenderingSettings _settings{.drawCount = maxDraws};
        float _time{};
    };
} // namespace Eugenix::Vulkan::Tutorial
