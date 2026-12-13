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
        Result<> prepareSample() override
        {

            EX_ASSIGN(_source, storage(totalBytes, nullptr));
            EX_TRY(_source->write(positions.data(), positionsBytes));
            EX_ASSIGN(_copy, storage(totalBytes, nullptr));

            EX_TRY(setupVao(_sourceVao, _source));
            EX_TRY(setupVao(_copyVao, _copy));
            _dirty = true;
            _copyPending = true;
            return {};
        }
        Result<> drawSample() override
        {

            // Both sides retain their last values until explicitly edited or copied.
            if (_dirty || _copyPending)
                EX_TRY(waitForFrames());
            if (_dirty)
            {
                EX_TRY(updateColors());
                _dirty = false;
            }
            if (_copyPending)
            {
                EX_TRY(copyBuffer());
                _copyPending = false;
            }

            clearColor(0.035f, 0.055f, 0.09f, 1);
            start(false);
            use(_program);
            _program.params.xOffset = -0.48f;
            select(_sourceVao);
            EX_TRY(vertices(3));
            _program.params.xOffset = 0.48f;
            select(_copyVao);
            EX_TRY(vertices(3));

            end();
            return {};
        }
        Result<> drawGui() override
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
            return {};
        }

      private:
        static constexpr std::array<float, 9> positions = {-0.35f, -0.45f, 0.0f,  0.35f, -0.45f,
                                                           0.0f,   0.0f,   0.45f, 0.0f};
        static constexpr size_t positionsBytes = sizeof(positions), colorsBytes = sizeof(positions),
                                totalBytes = positionsBytes + colorsBytes;
        Result<> setupVao(Mesh& vao, Buffer* buffer)
        {
            EX_TRY(vao.vertices(0, buffer, 3 * sizeof(float)));
            EX_TRY(vao.vertices(1, buffer, 3 * sizeof(float), positionsBytes));
            vao.attribute(0, 3, 0);
            vao.attribute(1, 3, 0, 1);
            return {};
        }
        Result<> updateColors()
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
                EX_TRY(_source->write(colors.data(), colorsBytes, positionsBytes));
            return {};
        }
        Result<> copyBuffer()
        {
            EX_TRY(_source->copyTo(cmd, *_copy));
            barrier(VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT, VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT);
            return {};
        }
        Buffer *_source{}, *_copy{};
        Mesh _sourceVao, _copyVao;

        glm::vec3 _color{0.12f, 0.6f, 0.95f};
        int _method{};
        bool _dirty{}, _copyPending{};
    };
} // namespace Eugenix::Vulkan::Tutorial
