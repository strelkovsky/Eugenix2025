#pragma once
#include "Engine/Math/Projection.h"
#include "SampleApp.h"
#include "Engine/Render/RenderQueue.h"
#include "SandboxCommon/Scenes/Object.h"
#include "SandboxCommon/Scenes/SceneInstances.h"
#include <span>
#include "Engine/Geometry/VertexFormats.h"
#include "SandboxCommon/Camera/LessonCamera.h"
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/constants.hpp>
#include <algorithm>
#include <functional>
#include <cstddef>
#include <numeric>

namespace Eugenix::Vulkan::Tutorial
{
    using Camera = Sandbox::LessonCamera;

    struct Mesh
    {
        VertexLayout layout;
        std::array<Buffer*, 4> streams{};
        std::array<VkDeviceSize, 4> offsets{};
        Buffer* indices{};

        Status vertices(uint32_t binding, Buffer* data, uint32_t stride, VkDeviceSize offset = 0)
        {
            if (binding >= streams.size())
                return fail(ErrorKind::InvalidState, "Invalid vertex binding");
            streams[binding] = data;
            offsets[binding] = offset;
            layout.strides[binding] = stride;
            return {};
        }

        void attribute(uint32_t location, uint32_t size, uint32_t offset, uint32_t binding = 0)
        {
            layout.attributes.push_back({location, size, offset, binding});
        }

        void attribute(uint32_t location, VkFormat format, uint32_t offset, uint32_t binding = 0)
        {
            layout.attributes.push_back({location, 0, offset, binding, format});
        }
    };

    // One block per draw. The same shader can be used several times with different material values.
    template <class T> struct Pass
    {
        Program program;
        T params{};
        Inputs inputs{};
    };

    class RasterLesson : public SampleApp
    {
        friend class SceneRenderer;

      protected:
        RasterLesson(const char* title, int frames) : SampleApp(title, 0, frames)
        {
            // Match the Y conversion in lessonPresent.frag.
            flipTargetPreviews = true;
        }
        bool encodedOutput{};
        virtual void update(float dt) {}

        // After camera playback and resize, while ImGui still accepts overlays.
        virtual Status prepareView() { return {}; }

        void moveCamera(Camera& camera, float dt)
        {
            if (!_cameraRecorder.playing())
            {
                camera.keyControl(getKeys(), dt);
                camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            }
            _lessonCamera = &camera.Pose();
        }

        // A sample may use a custom controller, or have no camera in its current mode.
        Eugenix::Scene::Camera* _lessonCamera{};
        bool _cameraCut{};

        Status controls() final
        {
            auto& io = ImGui::GetIO();
            std::fill_n(keys, GLFW_KEY_LAST + 1, false);
            if (!io.WantCaptureKeyboard)
                for (int key = GLFW_KEY_SPACE; key <= GLFW_KEY_LAST; ++key)
                    keys[key] = glfwGetKey(_window.GetGLFWWindow(), key) == GLFW_PRESS;
            buttons[GLFW_MOUSE_BUTTON_RIGHT] = !io.WantCaptureMouse && ImGui::IsMouseDown(1);
            _lessonCamera = nullptr;
            update(delta);
            EX_TRY(drawGui());
            _cameraCut = _lessonCamera && _cameraRecorder.apply(*_lessonCamera);
            EX_TRY(refreshTargets());
            instanceCursor = 0;
            bindings = {};
            boundMesh = nullptr;
            return prepareView();
        }

        int width() const
        {
            return int(extent.width);
        }
        int height() const
        {
            return int(extent.height);
        }
        bool* getKeys()
        {
            return keys;
        }
        bool* getMouseButtons()
        {
            return buttons;
        }
        float getXChange()
        {
            return ImGui::GetIO().MouseDelta.x;
        }
        float getYChange()
        {
            return -ImGui::GetIO().MouseDelta.y;
        }

        template <typename T> Result<Buffer*> upload(const T& data)
        {
            return storage(data.size() * sizeof(data[0]), data.data());
        }

        // Preserve the clip coordinates used by the lessons for reprojection and frustum planes.
        // The last vertex stage maps depth back to Vulkan's [0,1] range.
        static mat4 perspectiveNO(float fov, float aspect, float zNear, float zFar)
        {
            return Math::PerspectiveNO(fov, aspect, zNear, zFar);
        }

        static mat4 orthoNO(float l, float r, float b, float t, float n, float f)
        {
            return Math::OrthoNO(l, r, b, t, n, f);
        }

        Status uploadGeometry(const Geometry::MeshData& data, Geometry::VertexFormat format, Mesh& mesh,
                                uint32_t& indexCount)
        {
            if (data.vertices.empty() || data.indices.empty())
                return fail(ErrorKind::Initialization, "Empty mesh");

            EX_ASSIGN(mesh.indices, upload(data.indices));
            indexCount = static_cast<uint32_t>(data.indices.size());
            return Geometry::WithVertices(data, format, [&](const auto& stream, auto layout) -> Status
            {
                Buffer* vertices{};
                EX_ASSIGN(vertices, upload(stream));
                EX_TRY(mesh.vertices(0, vertices, sizeof(stream.front())));
                uint32_t location = 0;
                for (const auto& attribute : layout)
                    mesh.attribute(location++, attribute.components, attribute.offset);
                return {};
            });
        }

        Status uploadGeometry(const Geometry::Result& data, Geometry::VertexFormat format, Mesh& mesh,
                                uint32_t& indexCount)
        {
            if (!data)
                return fail(ErrorKind::Initialization, data.error());
            return uploadGeometry(*data, format, mesh, indexCount);
        }

        void clearColor(float r, float g, float b, float a)
        {
            background = {{r, g, b, a}};
        }
        void clearAttachment(uint32_t index, VkClearColorValue value, VkExtent2D size,
                             VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT)
        {
            VkClearAttachment attachment{};
            attachment.aspectMask = aspect;
            attachment.colorAttachment = index;
            attachment.clearValue.color = value;
            VkClearRect area{{{0, 0}, size}, 0, 1};
            ResourceEvents::clear(cmd, aspect == VK_IMAGE_ASPECT_COLOR_BIT ? index : ResourceEvents::depthSlot);
            vkCmdClearAttachments(cmd, 1, &attachment, 1, &area);
        }
        Status start(bool withDepth = true)
        {
            return begin({color}, withDepth ? depth : nullptr);
        }
        void select(const Mesh& mesh)
        {
            boundMesh = &mesh;
        }
        template <class T> void use(Pass<T>& pass)
        {
            active = &pass.program;
            parameters = &pass.params;
            parameterSize = sizeof(T);
            for (size_t i = 0; i < pass.inputs.textures.size(); ++i)
                if (pass.inputs.textures[i])
                    bindings.textures[i] = pass.inputs.textures[i];
        }

        template <class T> struct Kernel
        {
            const char* shader;
            T params{};
        };
        // Legacy lessons may still select a pass and a mesh incrementally.
        template <class T> Status run(const Kernel<T>& kernel, uint32_t x, uint32_t y = 1, uint32_t z = 1)
        {
            return run(kernel, bindings, x, y, z);
        }
        template <class T> Status run(const Kernel<T>& kernel, Inputs inputs, uint32_t x,
                                      uint32_t y = 1, uint32_t z = 1)
        {
            EX_ASSIGN(inputs.constants, writeParameters(kernel.params));
            return dispatch(kernel.shader, inputs, {}, x, y, z);
        }

        Status bindDraw()
        {
            return bindSelected(*active, bindings);
        }

        Status bindSelected(Program pipeline, Inputs inputs)
        {
            inputs.mesh = boundMesh;
            EX_ASSIGN(inputs.constants, writeUniforms(parameters, parameterSize));
            return bindGraphics(std::move(pipeline), inputs);
        }

        template <class T> Status bindDraw(Program pipeline, const T& params, Inputs inputs)
        {
            EX_ASSIGN(inputs.constants, writeParameters(params));
            return bindGraphics(std::move(pipeline), inputs);
        }

        Status bindGraphics(Program pipeline, const Inputs& inputs)
        {
            const auto* mesh = inputs.mesh;
            pipeline.clockwise = true;
            if (mesh && !pipeline.meshShader)
            {
                pipeline.vertexLayout = mesh->layout;
                for (uint32_t i = 0; i < mesh->streams.size(); ++i)
                {
                    if (auto stream = mesh->streams[i])
                        bindVertexBuffer(cmd, i, stream->handle(), mesh->offsets[i]);
                }
                if (mesh->indices)
                    bindIndexBuffer(cmd, mesh->indices->handle(), 0, VK_INDEX_TYPE_UINT32);
            }
            VkPipeline active{};
            EX_ASSIGN(active, graphics(pipeline));
            bindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, active);
            EX_TRY(bind(inputs));
            boundTopology = pipeline.inputTopology();
            if (pipeline.usesTextureTable && !heaps)
            {
                textureTable.bind(cmd);
                _stats.bindSet(textureTable.size, 0);
            }
            return {};
        }
        template <class T> Status vertices(const Program& program, const T& params, const Inputs& inputs,
                                           uint32_t count, uint32_t instances = 1)
        {
            EX_TRY(bindDraw(program, params, inputs));
            issueDraw(cmd, count, instances, 0, 0);
            _stats.draw(count, instances, boundTopology);
            return {};
        }

        Status vertices(uint32_t n, uint32_t instances = 1, uint32_t first = 0)
        {
            EX_TRY(bindDraw());
            issueDraw(cmd, n, instances, first, 0);
            _stats.draw(n, instances, boundTopology);
            return {};
        }
        Status drawTintedScene(auto& pass, std::span<const Sandbox::Scenes::Object> objects, uint32_t indexCount)
        {
            for (const auto& object : objects)
            {
                pass.params.model = object.model;
                // The depth-only variant has no material uniforms.
                if constexpr (requires { pass.params.tint; })
                    pass.params.tint = object.color;
                EX_TRY(indexed(indexCount));
            }
            return {};
        }

        Status drawQueue(auto& pass, Render::RenderQueue& queue, uint32_t indexCount)
        {
            using namespace Sandbox::Scenes;
            using Params = decltype(pass.params);
            static_assert(offsetof(Params, viewProjection) == 64, "SceneInstances.vert layout");
            constexpr bool deferred = requires { pass.params.tint; };
            constexpr auto layout = deferred ? InstanceLayout::Deferred : InstanceLayout::PBR;
            auto& stats = _stats.queue;
            stats.supportsInstancing = true;

            std::array<SceneInstance, instanceCapacity> instances;
            for (const auto batch : queue.Batches(stats))
            {
                if (stats.autoInstance &&
                    PackInstances(batch, layout, std::span(instances).subspan(instanceCursor)))
                {
                    if (!sceneInstances)
                        EX_ASSIGN(sceneInstances, frameStorage(sizeof(instances)));

                    // Each draw references its own slice until the frame completes.
                    const auto count = uint32_t(batch.size());
                    EX_TRY(sceneInstances->write(instances.data() + instanceCursor,
                                                 count * sizeof(SceneInstance),
                                                 instanceCursor * sizeof(SceneInstance)));
                    Program variant = pass.program;
                    variant.vertex = deferred ? "SceneDeferred.vert" : "ScenePBR.vert";
                    variant.fragment = deferred ? "SceneDeferred.frag" : "Scene" + pass.program.fragment;
                    auto inputs = bindings;
                    inputs.instances = sceneInstances;
                    EX_TRY(bindSelected(std::move(variant), inputs));
                    issueIndexed(cmd, indexCount, count, 0, 0, instanceCursor);
                    _stats.draw(indexCount, count, pass.program.inputTopology());
                    instanceCursor += count;
                    ++stats.instancedDraws;
                    stats.instancedItems += count;
                    continue;
                }

                for (const auto& item : batch)
                {
                    if constexpr (deferred)
                    {
                        pass.params.world = item.model;
                        pass.params.tint = glm::vec3(item.color);
                    }
                    else
                    {
                        const auto& sphere = PBRGrid()[item.dataIndex];
                        pass.params.model = item.model;
                        pass.params.metallic = sphere.metallic;
                        pass.params.roughness = sphere.roughness;
                    }
                    EX_TRY(indexed(indexCount));
                }
            }
            return {};
        }

        Status drawHDRScene(auto& pass, std::span<const Sandbox::Scenes::Object> objects, uint32_t indexCount)
        {
            for (const auto& object : objects)
            {
                pass.params.model = object.model;
                pass.params.albedo = object.color;
                pass.params.emissive = object.surface == Sandbox::Scenes::Surface::Emissive;
                EX_TRY(indexed(indexCount));
            }
            return {};
        }

        Status indexed(uint32_t n, uint32_t instances = 1, uint32_t first = 0, int base = 0)
        {
            EX_TRY(bindDraw());
            drawIndexedBound(n, instances, first, base);
            return {};
        }

        // Reuse a single material and uniform binding for multiple disjoint index ranges.
        void drawIndexedBound(uint32_t n, uint32_t instances, uint32_t first, int base,
                              uint32_t firstInstance = 0)
        {
            issueIndexed(cmd, n, instances, first, base, firstInstance);
            _stats.draw(n, instances, boundTopology);
        }
        Status present() override
        {
            Push pushData;
            pushData.mode.x = encodedOutput;
            EX_TRY(fullscreen("lessonPresent.frag", {.textures = {result}}, pushData));
            return {};
        }

        Inputs bindings{};

      private:
        bool keys[GLFW_KEY_LAST + 1]{}, buttons[GLFW_MOUSE_BUTTON_LAST + 1]{};
        Buffer* sceneInstances{};
        uint32_t instanceCursor{};
        const Mesh* boundMesh{};
        VkPrimitiveTopology boundTopology{};
        const Program* active{};
        const void* parameters{};
        size_t parameterSize{};
    };
} // namespace Eugenix::Vulkan::Tutorial
