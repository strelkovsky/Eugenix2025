#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{

    class LearnOpenGLAdvancedDataApp final : public RasterLesson
    {
      public:
        LearnOpenGLAdvancedDataApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) float xOffset{};
        };
        Pass<ProgramParams> _program{{"AdvancedData.vert", "AdvancedData.frag"}};

      protected:
        void prepareSample() override
        {

            _source = storage(totalBytes, nullptr);
            _source->write(positions.data(), positionsBytes);
            _copy = storage(totalBytes, nullptr);

            setupVao(_sourceVao, _source);
            setupVao(_copyVao, _copy);
            _dirty = true;
            _copyPending = true;
        }
        void drawSample() override
        {

            if (_dirty)
            {
                updateColors();
                _dirty = false;
            }
            if (_copyPending)
            {
                copyBuffer();
                _copyPending = false;
            }

            clearColor(0.035f, 0.055f, 0.09f, 1);
            start(false);
            use(_program);
            _program.params.xOffset = -0.48f;
            select(_sourceVao);
            vertices(3);
            _program.params.xOffset = 0.48f;
            select(_copyVao);
            vertices(3);

            end();
        }
        void drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(430, 220), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: advanced buffer data");
            ImGui::TextUnformatted("Left: source buffer | Right: GPU copy");
            if (ImGui::ColorEdit3("Source color", &_color.x))
                _dirty = true;
            const char* methods[] = {"Buffer subdata", "Mapped range"};
            ImGui::Combo("Update method", &_method, methods, IM_ARRAYSIZE(methods));
            if (ImGui::Button("Copy source to right"))
                _copyPending = true;
            ImGui::Text("Positions: %zu bytes; colors: %zu bytes", positionsBytes, colorsBytes);
            ImGui::TextUnformatted("Change source, then copy: right stays unchanged until copied.");
            ImGui::End();
        }

      private:
        static constexpr std::array<float, 9> positions = {-0.35f, -0.45f, 0.0f,  0.35f, -0.45f,
                                                           0.0f,   0.0f,   0.45f, 0.0f};
        static constexpr size_t positionsBytes = sizeof(positions), colorsBytes = sizeof(positions),
                                totalBytes = positionsBytes + colorsBytes;
        void setupVao(Mesh& vao, Buffer* buffer)
        {
            vao.vertices(0, buffer, 3 * sizeof(float));
            vao.vertices(1, buffer, 3 * sizeof(float), positionsBytes);
            vao.attribute(0, 3, 0);
            vao.attribute(1, 3, 0, 1);
        }
        void updateColors()
        {

            const std::array<float, 9> colors = {
                _color.x, _color.y, _color.z, _color.x * 0.35f, _color.y * 0.35f, _color.z * 0.35f,
                0.95f,    0.95f,    0.95f};
            if (_method == 0)
            {
                vkCmdUpdateBuffer(cmd, _source->handle(), positionsBytes, colorsBytes, colors.data());
                barrier(VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT,
                        VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT);
            }
            else
                std::memcpy(_source->mapped<std::byte>().data() + positionsBytes, colors.data(), colorsBytes);
        }
        void copyBuffer()
        {
            _source->copyTo(cmd, *_copy);
            barrier(VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT, VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT);
        }
        Buffer *_source{}, *_copy{};
        Mesh _sourceVao, _copyVao;

        glm::vec3 _color{0.12f, 0.6f, 0.95f};
        int _method{};
        bool _dirty{}, _copyPending{};
    };
} // namespace Eugenix::Vulkan::Tutorial
