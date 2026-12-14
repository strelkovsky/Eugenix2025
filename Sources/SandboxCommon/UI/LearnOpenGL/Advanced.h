#pragma once

#include <glm/glm.hpp>
#include <imgui.h>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace Eugenix::Sandbox::UI
{
    struct AdvancedDataSettings
    {
        glm::vec3 color{0.12f, 0.6f, 0.95f};
        int method{};
    };

    inline void DrawAdvancedData(AdvancedDataSettings& settings, std::size_t positionsBytes,
                                 std::size_t colorsBytes, bool& dirty, bool& copyPending)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(430, 220), ImGuiCond_Appearing);
        ImGui::Begin("LearnOpenGL: advanced buffer data");
        ImGui::TextUnformatted("Left: source buffer | Right: GPU copy");
        if (ImGui::ColorEdit3("Source color", &settings.color.x))
            dirty = true;
        const char* methods[] = {"Buffer subdata", "Mapped range"};
        ImGui::Combo("Update method", &settings.method, methods, IM_ARRAYSIZE(methods));
        if (ImGui::Button("Copy source to right"))
            copyPending = true;
        ImGui::Text("Positions: %zu bytes; colors: %zu bytes", positionsBytes, colorsBytes);
        ImGui::TextUnformatted("Change source, then copy: right stays unchanged until copied.");
        ImGui::End();
    }

    struct AdvancedGLSLSettings
    {
        float fieldOfView{45.0f};
        int viewMode{};
        bool animate{};
    };

    inline void DrawAdvancedGLSL(AdvancedGLSLSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(390.0f, 205.0f), ImGuiCond_Appearing);
        ImGui::Begin("LearnOpenGL: Advanced GLSL");

        const char* modes[] = {"Program colors", "Front / back faces", "Fragment coordinates",
                               "Fragment depth", "Vertex ID colors"};

        ImGui::Combo("View", &settings.viewMode, modes, IM_ARRAYSIZE(modes));
        ImGui::SliderFloat("Field of view", &settings.fieldOfView, 30.0f, 75.0f);
        ImGui::Checkbox("Animate rotation", &settings.animate);
        ImGui::TextUnformatted("Front = green; back = red.");
        ImGui::TextUnformatted("Both programs use the same camera UBO.");
        ImGui::TextUnformatted("WASD/Q,E: move; RMB: look.");
        ImGui::End();
    }

    struct AntiAliasingSettings
    {
        int sampleIndex{};
        int viewMode{};
        int resolutionIndex{2};
        bool checker{};
        bool animate{};
    };

    [[nodiscard]] inline bool DrawAntiAliasing(AntiAliasingSettings& settings,
                                               std::span<const int> supportedSamples, int targetWidth,
                                               int targetHeight)
    {
        bool resize = false;
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(450.0f, 280.0f), ImGuiCond_Appearing);
        ImGui::Begin("LearnOpenGL: Anti Aliasing");
        const char* views[] = {"Split: 1x | MSAA", "No AA", "MSAA", "Difference x5"};
        ImGui::Combo("View", &settings.viewMode, views, IM_ARRAYSIZE(views));
        if (supportedSamples.empty())
        {
            ImGui::TextUnformatted("No common multisample format; showing 1x only.");
        }
        else
        {
            const int last = static_cast<int>(supportedSamples.size()) - 1;
            const int index = std::clamp(settings.sampleIndex, 0, last);
            resize = index != settings.sampleIndex;
            settings.sampleIndex = index;
            const std::string current = std::to_string(supportedSamples[settings.sampleIndex]) + "x";
            if (ImGui::BeginCombo("MSAA samples", current.c_str()))
            {
                for (int i = 0; i < static_cast<int>(supportedSamples.size()); ++i)
                {
                    const std::string label = std::to_string(supportedSamples[i]) + "x";
                    if (ImGui::Selectable(label.c_str(), i == settings.sampleIndex))
                    {
                        settings.sampleIndex = i;
                        resize = true;
                    }
                }
                ImGui::EndCombo();
            }
        }
        const char* scales[] = {"Full resolution", "Half resolution", "Quarter resolution"};
        if (ImGui::Combo("Scene resolution", &settings.resolutionIndex, scales, IM_ARRAYSIZE(scales)))
        {
            resize = true;
        }
        ImGui::Checkbox("Shader checker pattern", &settings.checker);
        ImGui::Checkbox("Animate rotation", &settings.animate);
        ImGui::Text("Scene target: %d x %d pixels", targetWidth, targetHeight);
        ImGui::TextUnformatted("Nearest scaling exposes individual scene pixels.");
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::End();
        return resize;
    }

    struct ComputeImageSettings
    {
        int mode{};
        bool paused{};
    };

    inline void DrawComputeImage(ComputeImageSettings& settings, int imageWidth, int imageHeight)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(400, 150), ImGuiCond_Appearing);
        ImGui::Begin("LearnOpenGL: Compute Image");
        const char* modes[] = {"Gradient", "Work groups", "Local invocations"};
        ImGui::Combo("View", &settings.mode, modes, IM_ARRAYSIZE(modes));
        ImGui::Checkbox("Pause", &settings.paused);
        ImGui::Text("Image %d x %d; groups 8 x 8", imageWidth, imageHeight);
        ImGui::End();
    }

    struct EnvironmentSettings
    {
        int mode{};
        float ior{1.52f};
    };

    inline void DrawEnvironment(EnvironmentSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(340, 150), ImGuiCond_Appearing);
        ImGui::Begin("LearnOpenGL: environment mapping");
        const char* modes[] = {"Reflection", "Refraction"};
        ImGui::Combo("Mode", &settings.mode, modes, IM_ARRAYSIZE(modes));
        ImGui::SliderFloat("Refractive index", &settings.ior, 1.0f, 2.5f, "%.2f");
        ImGui::TextUnformatted("WASD/Q,E: move; RMB: look");
        ImGui::End();
    }

    struct GeometryShaderSettings
    {
        float houseSize{0.22f};
        float explosion{1.0f};
        float normalLength{0.6f};
        int mode{};
        bool animate{true};
    };

    inline void DrawGeometryShader(GeometryShaderSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(420.0f, 205.0f), ImGuiCond_Appearing);
        ImGui::Begin("LearnOpenGL: Geometry Shader");
        const char* modes[] = {"Points to houses", "Exploding triangles", "Vertex normals"};
        ImGui::Combo("Exercise", &settings.mode, modes, IM_ARRAYSIZE(modes));
        if (settings.mode == 0)
        {
            ImGui::SliderFloat("House size", &settings.houseSize, 0.08f, 0.35f);
            ImGui::TextUnformatted("4 points -> 4 triangle strips, 5 vertices each.");
        }
        else if (settings.mode == 1)
        {
            ImGui::SliderFloat("Displacement", &settings.explosion, 0.0f, 2.0f);
            ImGui::Checkbox("Animate", &settings.animate);
            ImGui::TextUnformatted("Each triangle moves along its face normal.");
        }
        else
        {
            ImGui::SliderFloat("Normal length", &settings.normalLength, 0.1f, 1.5f);
            ImGui::TextUnformatted("Orange lines: normals at triangle vertices.");
            ImGui::TextUnformatted("Shared corners are repeated for each face.");
        }
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look (3D).");
        ImGui::End();
    }

    struct InstancingSettings
    {
        int exercise{};
        int count{2000};
        bool useOffsets{true};
        bool instanced{true};
    };

    inline void DrawInstancing(InstancingSettings& settings, int maxInstances, uint32_t drawCalls,
                               float submissionMs)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(450.0f, 240.0f), ImGuiCond_Appearing);
        ImGui::Begin("LearnOpenGL: Instancing");
        const char* exercises[] = {"100 quads", "Asteroid field"};
        ImGui::Combo("Exercise", &settings.exercise, exercises, IM_ARRAYSIZE(exercises));
        if (settings.exercise == 0)
        {
            ImGui::Checkbox("Use instanced offset attribute", &settings.useOffsets);
            ImGui::TextUnformatted("Off: gl_InstanceID computes grid coordinates.");
            ImGui::TextUnformatted("On: offsets come from a buffer with divisor 1.");
            ImGui::TextUnformatted("100 quads, 1 draw call.");
        }
        else
        {
            ImGui::Checkbox("Use instanced draw", &settings.instanced);
            ImGui::SliderInt("Asteroids", &settings.count, 1, maxInstances);
            ImGui::Text("Asteroid draw calls: %u", drawCalls);
            ImGui::Text("CPU submission: %.3f ms", submissionMs);
            ImGui::TextWrapped("Timing excludes setup, GPU execution and the planet draw.");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        }
        ImGui::End();
    }

    struct WeightedOITSettings
    {
        float alpha{0.55f};
        int mode{1};
        bool reverse{};
    };

    inline void DrawWeightedOIT(WeightedOITSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(420, 170), ImGuiCond_Appearing);
        ImGui::Begin("LearnOpenGL: Weighted OIT");
        const char* modes[] = {"Alpha blending", "Weighted OIT", "Revealage", "Weighted color"};
        ImGui::Combo("View", &settings.mode, modes, IM_ARRAYSIZE(modes));
        ImGui::SliderFloat("Opacity", &settings.alpha, 0.05f, 0.95f);
        ImGui::Checkbox("Reverse draw order", &settings.reverse);
        ImGui::TextUnformatted("Opaque bar occludes the farther circles.");
        ImGui::End();
    }

    inline void DrawFramebufferPipeline(int& mode, bool showCombo)
    {
        ImGui::Begin("Select FB pipeline");
        if (showCombo)
        {
            const char* effects[] = {"Simple", "Color inverse", "Grayscale", "Kernel", "Blur"};
            ImGui::Combo("Pipeline", &mode, effects, IM_ARRAYSIZE(effects));
        }
        ImGui::Text("Selected - %d\n1 - Simple\n2 - ColorInverse\n3 - GrayScale\n4 - Kernel\n5 - Blur",
                    mode + 1);
        ImGui::End();
    }
} // namespace Eugenix::Sandbox::UI
