#pragma once
#include "SampleApp.h"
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

        Result<> vertices(uint32_t binding, Buffer* data, uint32_t stride, VkDeviceSize offset = 0)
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
      protected:
        RasterLesson(const char* title, int frames) : SampleApp(title, 0, frames) {}
        bool encodedOutput{};
        virtual void update(float dt) {}
        Result<> controls() final
        {
            auto& io = ImGui::GetIO();
            std::fill_n(keys, GLFW_KEY_LAST + 1, false);
            if (!io.WantCaptureKeyboard)
                for (int key = GLFW_KEY_SPACE; key <= GLFW_KEY_LAST; ++key)
                    keys[key] = glfwGetKey(_window.GetGLFWWindow(), key) == GLFW_PRESS;
            buttons[GLFW_MOUSE_BUTTON_RIGHT] = !io.WantCaptureMouse && ImGui::IsMouseDown(1);
            update(delta);
            EX_TRY(drawGui());
            EX_TRY(refreshTargets());
            cursor = 0;
            bindings = {};
            boundMesh = nullptr;
            return {};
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
            auto m = glm::perspectiveRH(fov, aspect, zNear, zFar);
            m[2][2] = -(zFar + zNear) / (zFar - zNear);
            m[3][2] = -2.f * zFar * zNear / (zFar - zNear);
            return m;
        }
        static mat4 orthoNO(float l, float r, float b, float t, float n, float f)
        {
            auto m = glm::orthoRH(l, r, b, t, n, f);
            m[2][2] = -2.f / (f - n);
            m[3][2] = -(f + n) / (f - n);
            return m;
        }

        Result<> uploadGeometry(const Geometry::Result& data, Geometry::VertexFormat format, Mesh& mesh,
                                uint32_t& indexCount)
        {
            if (!data)
                return fail(ErrorKind::Initialization, data.error());

            EX_ASSIGN(mesh.indices, upload(data->indices));
            indexCount = static_cast<uint32_t>(data->indices.size());
            return Geometry::WithVertices(*data, format, [&](const auto& stream, auto layout) -> Result<>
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

        static glm::vec3 faceDirection(int face, float s, float t)
        {
            switch (face)
            {
            case 0:
                return glm::normalize(glm::vec3(1.0f, -t, -s));
            case 1:
                return glm::normalize(glm::vec3(-1.0f, -t, s));
            case 2:
                return glm::normalize(glm::vec3(s, 1.0f, t));
            case 3:
                return glm::normalize(glm::vec3(s, -1.0f, -t));
            case 4:
                return glm::normalize(glm::vec3(s, -t, 1.0f));
            default:
                return glm::normalize(glm::vec3(-s, -t, -1.0f));
            }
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
            vkCmdClearAttachments(cmd, 1, &attachment, 1, &area);
        }
        void start(bool withDepth = true)
        {
            begin({color}, withDepth ? depth : nullptr);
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

        Result<> storeParameters()
        {
            if (!constants)
            {
                VkPhysicalDeviceProperties props{};
                vkGetPhysicalDeviceProperties(_physicalDevice, &props);
                alignment = size_t(props.limits.minUniformBufferOffsetAlignment);
                EX_ASSIGN(constants,
                          frameStorage(std::max(size_t(1024 * 1024),
                                                size_t(maxDraws) * std::max(alignment, size_t(256)))));
            }
            cursor = (cursor + alignment - 1) & ~(alignment - 1);
            if (cursor + parameterSize > constants->size())
                return fail(ErrorKind::InvalidState, "Draw uniform buffer is full");
            EX_TRY(constants->write(parameters, parameterSize, cursor));
            bindings.constants = {constants->handle(), cursor, parameterSize};
            cursor += parameterSize;
            return {};
        }
        template <class T> struct Kernel
        {
            const char* shader;
            T params{};
        };
        template <class T> Result<> run(const Kernel<T>& kernel, uint32_t x, uint32_t y = 1, uint32_t z = 1)
        {
            parameters = &kernel.params;
            parameterSize = sizeof(T);
            EX_TRY(storeParameters());
            EX_TRY(dispatch(kernel.shader, bindings, {}, x, y, z));
            return {};
        }
        Result<> bindDraw()
        {
            EX_TRY(storeParameters());
            Program pipeline = *active;
            pipeline.clockwise = true;
            if (boundMesh)
            {
                pipeline.vertexLayout = boundMesh->layout;
                for (uint32_t i = 0; i < boundMesh->streams.size(); ++i)
                {
                    if (auto stream = boundMesh->streams[i])
                    {
                        VkBuffer handle = stream->handle();
                        vkCmdBindVertexBuffers(cmd, i, 1, &handle, &boundMesh->offsets[i]);
                    }
                }
                if (boundMesh->indices)
                    vkCmdBindIndexBuffer(cmd, boundMesh->indices->handle(), 0, VK_INDEX_TYPE_UINT32);
            }
            VkPipeline active{};
            EX_ASSIGN(active, graphics(pipeline));
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, active);
            ++_stats.pipelineBinds;
            EX_TRY(bind(bindings));
            return {};
        }
        Result<> vertices(uint32_t n, uint32_t instances = 1, uint32_t first = 0)
        {
            EX_TRY(bindDraw());
            vkCmdDraw(cmd, n, instances, first, 0);
            _stats.draw(n, instances, active->inputTopology());
            return {};
        }
        Result<> indexed(uint32_t n, uint32_t instances = 1, uint32_t first = 0, int base = 0)
        {
            EX_TRY(bindDraw());
            vkCmdDrawIndexed(cmd, n, instances, first, base, 0);
            _stats.draw(n, instances, active->inputTopology());
            return {};
        }
        Result<> present() override
        {
            Push pushData;
            pushData.mode.x = encodedOutput;
            EX_TRY(fullscreen("lessonPresent.frag", {.textures = {result}}, pushData));
            return {};
        }

        Inputs bindings{};

      private:
        bool keys[GLFW_KEY_LAST + 1]{}, buttons[GLFW_MOUSE_BUTTON_LAST + 1]{};
        const Mesh* boundMesh{};
        const Program* active{};
        const void* parameters{};
        Buffer* constants{};
        size_t cursor{}, parameterSize{}, alignment{};
    };
} // namespace Eugenix::Vulkan::Tutorial
