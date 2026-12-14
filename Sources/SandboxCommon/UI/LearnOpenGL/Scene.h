#pragma once

#include "SandboxCommon/Math/Heightmap.h"
#include <glm/glm.hpp>
#include <imgui.h>
#include <cstdint>

namespace Eugenix::Sandbox::UI
{
    struct BreakoutSettings
    {
        int effect{};
        int level{};
        bool showParticles{true};
        bool sound{};
    };

    [[nodiscard]] inline bool DrawBreakout(BreakoutSettings& settings, int lives, int bricks, bool won,
                                           bool gameOver, float wideTime)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(480, 230), ImGuiCond_Appearing);
        ImGui::SetNextWindowBgAlpha(0.85f);
        ImGui::Begin("LearnOpenGL: Breakout");
        ImGui::Text("Lives: %d | Bricks: %d", lives, bricks);
        const char* status = won ? "Victory! Press R to restart."
                                 : (gameOver ? "Game over. Press R to restart."
                                             : "A/D or arrows: move; Space: launch; R: restart");
        ImGui::TextUnformatted(status);
        const char* levels[] = {"Level 1", "Level 2", "Level 3"};
        const bool restart = ImGui::Combo("Level", &settings.level, levels, IM_ARRAYSIZE(levels));
        const char* effects[] = {"None", "Wave", "Invert"};
        ImGui::Combo("Postprocess", &settings.effect, effects, IM_ARRAYSIZE(effects));
        ImGui::Checkbox("Particles", &settings.showParticles);
#if defined(_WIN32)
        ImGui::Checkbox("Sound effects", &settings.sound);
#endif
        ImGui::Text("Wide paddle: %.1f s", wideTime);
        ImGui::End();
        return restart;
    }

    struct HeightmapSettings
    {
        float heightScale{1.0f};
        bool wireframe{};
    };

    inline void DrawHeightmap(HeightmapSettings& settings, uint32_t indexCount)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(390, 160), ImGuiCond_Appearing);
        ImGui::Begin("LearnOpenGL: CPU Heightmap");
        ImGui::SliderFloat("Height scale", &settings.heightScale, 0.0f, 3.0f);
        ImGui::Checkbox("Wireframe", &settings.wireframe);
        constexpr int gridSize = Sandbox::Heightmap::GridSize;
        ImGui::Text("CPU grid: %d x %d; triangles: %u", gridSize, gridSize, indexCount / 3);
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::End();
    }

    struct SceneGraphSettings
    {
        bool culling{true};
        bool animate{true};
    };

    inline void DrawSceneGraph(SceneGraphSettings& settings, int visible, int tested)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(430, 180), ImGuiCond_Appearing);
        ImGui::Begin("LearnOpenGL: Scene Graph and Culling");
        ImGui::Checkbox("Frustum culling", &settings.culling);
        ImGui::Checkbox("Animate parent", &settings.animate);
        ImGui::Text("Drawn: %d / %d", visible, tested);
        ImGui::TextUnformatted("Orange and blue cubes inherit parent rotation.");
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::End();
    }

    struct SkeletalAnimationSettings
    {
        float speed{1.0f};
        bool animate{true};
        bool bindPose{};
        bool viewWeights{true};
    };

    inline void DrawSkeletalAnimation(SkeletalAnimationSettings& settings, float& time)
    {
        ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(ImVec2(425, 190), ImGuiCond_Appearing);
        ImGui::Begin("LearnOpenGL: Skeletal Animation");
        ImGui::Checkbox("Animate", &settings.animate);
        ImGui::Checkbox("Bind pose", &settings.bindPose);
        ImGui::Checkbox("Show bone weights", &settings.viewWeights);
        ImGui::SliderFloat("Animation speed", &settings.speed, 0.0f, 2.0f);
        ImGui::SliderFloat("Clip time", &time, 0.0f, 3.999f);
        ImGui::TextUnformatted("Blue: root bone; orange: child bone.");
        ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
        ImGui::End();
    }

    struct TextRenderingSettings
    {
        glm::vec3 color{0.9f, 0.9f, 0.8f};
        float scale{1.0f};
    };

    inline void DrawTextRendering(TextRenderingSettings& settings)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
        ImGui::Begin("LearnOpenGL: Text Rendering");
        ImGui::SliderFloat("Scale", &settings.scale, 0.4f, 2.0f);
        ImGui::ColorEdit3("Text color", &settings.color.x);
        ImGui::TextUnformatted("Rasterized once at 48 px; ASCII only.");
        ImGui::End();
    }
} // namespace Eugenix::Sandbox::UI
