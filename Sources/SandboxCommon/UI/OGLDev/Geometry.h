#pragma once

#include <glm/glm.hpp>
#include <imgui.h>
#include <array>
#include <cstddef>
#include <cstdint>

namespace Eugenix::Sandbox::UI
{
    struct TessellationSettings
    {
        float tessLevel{16.0f};
        float displacement{1.8f};
        bool adaptive{true};
        bool wireframe{true};
    };

    inline void DrawTessellation(TessellationSettings& settings, float maxTessLevel)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(380, 185), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev 30: Basic Tessellation");
        ImGui::SetNextItemWidth(200.0f);
        ImGui::SliderFloat("Tessellation level", &settings.tessLevel, 1.0f, maxTessLevel, "%.0f");
        ImGui::SetNextItemWidth(200.0f);
        ImGui::SliderFloat("Displacement", &settings.displacement, 0.0f, 3.0f);
        ImGui::Checkbox("Adaptive to camera distance", &settings.adaptive);
        ImGui::Checkbox("Show generated triangles", &settings.wireframe);
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::TextUnformatted("Z: toggle wireframe; +/-: displacement.");
        ImGui::End();
    }

    struct PNTrianglesSettings
    {
        float tessLevel{8.0f};
        bool pnEnabled{true};
        bool wireframe{true};
        bool rotate{true};
    };

    inline void DrawPNTriangles(PNTrianglesSettings& settings, float maxTessLevel)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(385, 175), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev 31: PN Triangles");
        ImGui::TextUnformatted("Left: original mesh. Right: tessellated mesh.");
        ImGui::SetNextItemWidth(200.0f);
        ImGui::SliderFloat("Tessellation level", &settings.tessLevel, 1.0f, maxTessLevel, "%.0f");
        ImGui::Checkbox("PN curved surface", &settings.pnEnabled);
        ImGui::Checkbox("Show generated triangles", &settings.wireframe);
        ImGui::Checkbox("Rotate models", &settings.rotate);
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look. Z: wireframe.");
        ImGui::End();
    }

    struct InstancedGridSettings
    {
        int gridSide{12};
        bool instanced{true};
        bool animate{true};
    };

    inline void DrawInstancedGrid(InstancedGridSettings& settings, int maxGridSide, std::size_t instanceCount,
                                  uint32_t drawCalls, float submissionMs)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(430, 225), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev 33: Instanced Rendering");
        ImGui::Checkbox("Use instanced draw", &settings.instanced);
        ImGui::SliderInt("Grid side", &settings.gridSide, 1, maxGridSide);
        ImGui::Checkbox("Animate objects", &settings.animate);
        ImGui::Text("Instances: %zu   Draw calls: %u", instanceCount, drawCalls);
        ImGui::Text("CPU draw submission: %.3f ms", submissionMs);
        ImGui::TextWrapped("Submission timing excludes matrix generation, buffer upload and GPU execution.");
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look. I: switch mode.");
        ImGui::End();
    }

    struct SilhouetteSettings
    {
        glm::vec3 lightPosition{3.0f, 2.5f, 0.0f};
        bool animateLight{true};
        bool rotateObject{true};
        bool showSilhouette{true};
    };

    inline void DrawSilhouette(SilhouetteSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(385.0f, 195.0f), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev 39: Silhouette Detection");
        ImGui::TextWrapped("Red edges separate faces oriented toward and away from the point light.");
        ImGui::Checkbox("Show silhouette", &settings.showSilhouette);
        ImGui::Checkbox("Animate light", &settings.animateLight);
        if (ImGui::SliderFloat3("Light position", &settings.lightPosition.x, -5.0f, 5.0f))
            settings.animateLight = false;
        ImGui::Checkbox("Rotate object", &settings.rotateObject);
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::TextUnformatted("Tab: toggle silhouette. P: pause light.");
        ImGui::End();
    }

    struct QuadTessellationSettings
    {
        std::array<float, 4> outer{6.0f, 6.0f, 6.0f, 6.0f};
        std::array<float, 2> inner{6.0f, 6.0f};
        int spacing{};
        bool wireframe{true};
    };

    inline void DrawQuadTessellation(QuadTessellationSettings& settings, float maxLevel)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(410.0f, 315.0f), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev video 51: Quad Tessellation");

        const char* spacingModes[] = {"Equal spacing", "Fractional even", "Fractional odd"};
        ImGui::Combo("Spacing", &settings.spacing, spacingModes, IM_ARRAYSIZE(spacingModes));
        ImGui::SliderFloat("Outer left", &settings.outer[0], 0.0f, maxLevel);
        ImGui::SliderFloat("Outer bottom", &settings.outer[1], 0.0f, maxLevel);
        ImGui::SliderFloat("Outer right", &settings.outer[2], 0.0f, maxLevel);
        ImGui::SliderFloat("Outer top", &settings.outer[3], 0.0f, maxLevel);
        ImGui::SliderFloat("Inner horizontal", &settings.inner[0], 1.0f, maxLevel);
        ImGui::SliderFloat("Inner vertical", &settings.inner[1], 1.0f, maxLevel);
        ImGui::Checkbox("Show generated triangles", &settings.wireframe);
        ImGui::TextUnformatted("Outer level 0 discards the patch.");
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::End();
    }

    struct VertexPullingSettings
    {
        int selectedVertex{-1};
        bool rotate{};
    };

    inline void DrawVertexPulling(VertexPullingSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(390.0f, 160.0f), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev video 53: Vertex Pulling");
        ImGui::TextUnformatted("Left: vertex attributes. Right: SSBO pulling.");
        ImGui::TextUnformatted("Both use the same vertex and index buffers.");
        ImGui::SetNextItemWidth(150.0f);
        ImGui::SliderInt("Vertex ID (-1: none)", &settings.selectedVertex, -1, 3);
        ImGui::Checkbox("Rotate", &settings.rotate);
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::End();
    }

    struct EndlessGridSettings
    {
        float cellSize{0.25f};
        float gridRadius{80.0f};
        float minPixels{5.0f};
        bool showAxes{true};
    };

    inline void DrawEndlessGrid(EndlessGridSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(370.0f, 175.0f), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev video 54: Endless Grid");
        ImGui::SetNextItemWidth(170.0f);
        ImGui::SliderFloat("Cell size", &settings.cellSize, 0.05f, 2.0f, "%.2f");
        ImGui::SetNextItemWidth(170.0f);
        ImGui::SliderFloat("Grid radius", &settings.gridRadius, 20.0f, 150.0f, "%.0f");
        ImGui::SetNextItemWidth(170.0f);
        ImGui::SliderFloat("Minimum pixels", &settings.minPixels, 2.0f, 20.0f, "%.1f");
        ImGui::Checkbox("Show world axes", &settings.showAxes);
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::End();
    }

    struct IndirectRenderingSettings
    {
        int drawCount{1};
        bool indirect{true};
        bool animate{true};
    };

    inline void DrawIndirectRendering(IndirectRenderingSettings& settings, int maxDraws)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(405.0f, 180.0f), ImGuiCond_Appearing);
        ImGui::Begin("OGLDev video 58: Indirect rendering");
        ImGui::Checkbox("Multi-draw indirect", &settings.indirect);
        ImGui::SetNextItemWidth(160.0f);
        ImGui::SliderInt("Objects", &settings.drawCount, 1, maxDraws);
        ImGui::Checkbox("Animate", &settings.animate);
        ImGui::Text("Draw commands: %d", settings.drawCount);
        ImGui::Text("Draw API calls: %d", settings.indirect ? 1 : settings.drawCount);
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::End();
    }
} // namespace Eugenix::Sandbox::UI
