#include "SandboxCommon/UI/LearnOpenGL/Advanced.h"
#include "SandboxCommon/UI/LearnOpenGL/Lights.h"
#include "SandboxCommon/UI/LearnOpenGL/Scene.h"
#include "SandboxCommon/UI/OGLDev/Camera.h"
#include "SandboxCommon/UI/OGLDev/Lighting.h"
#include "SandboxCommon/UI/OGLDev/Simulation.h"

#include <array>
#include <cstdio>

namespace
{
    using namespace Eugenix::Sandbox;

    int failures{};

    void check(bool valid, const char* message)
    {
        if (!valid)
        {
            std::fprintf(stderr, "%s\n", message);
            ++failures;
        }
    }

    void frame(auto draw)
    {
        ImGui::NewFrame();
        draw();
        ImGui::Render();
    }

    void checkTweakUI()
    {
        struct Shape
        {
            unsigned count{36};
        };

        std::array<Shape, 6> shapes{};
        UI::TweakUISettings settings;
        LessonCamera camera;
        float angle = 1.0f;
        const auto draw = [&] { UI::DrawTweakUI(settings, camera, angle, shapes); };

        frame(draw);
        check(settings.selectedMesh == 0 && settings.autoRotate, "Initial mesh and animation");
        auto& io = ImGui::GetIO();
        for (int i = 5; i >= 0; --i)
        {
            const auto key = static_cast<ImGuiKey>(ImGuiKey_1 + i);
            io.AddKeyEvent(key, true);
            frame(draw);
            check(settings.selectedMesh == i, "Mesh selection via keys 1-6");
            io.AddKeyEvent(key, false);
            frame(draw);
        }
        check(ImGui::GetDrawData()->TotalVtxCount > 0, "Panel generated draw data");
        check(angle == 1.0f, "UI must not advance rotation");
    }

    void checkLights()
    {
        int selected = 7;
        std::array<Light, 2> lights{};
        lights[1].type = LightType::Spot;
        lights[1].direction = {0, 0, -3};
        const auto draw = [&](std::span<Light> items)
        {
            ImGui::Begin("Light Control");
            UI::DrawLightControls(items, selected);
            ImGui::End();
        };

        frame([&] { draw({}); });
        frame([&] { draw(lights); });
        check(selected == 1 && lights[1].direction.z == -1, "Light selection and normalized spot direction");
        selected = 0;
        lights[0].direction = glm::vec3(0);
        frame([&] { draw(lights); });
        check(lights[0].direction == glm::vec3(0), "Zero direction stays finite");
    }

    void checkRequests()
    {
        UI::AntiAliasingSettings aa;
        const std::array samples{2, 4};
        aa.sampleIndex = 3;
        frame([&] { check(!UI::DrawAntiAliasing(aa, {}, 256, 192), "Empty MSAA list"); });
        frame([&] { check(UI::DrawAntiAliasing(aa, samples, 256, 192), "MSAA selection corrected"); });
        check(aa.sampleIndex == 1, "MSAA index in range");
        frame([&] { check(!UI::DrawAntiAliasing(aa, samples, 256, 192), "No repeated resize"); });

        UI::ComputeParticlesSettings particles;
        UI::ComputeClothSettings cloth;
        UI::BreakoutSettings game;
        float elapsed = 0.25f;
        frame(
            [&]
            {
                check(!UI::DrawComputeParticles(particles, 65536, elapsed), "No particle reset");
                check(!UI::DrawComputeCloth(cloth, elapsed), "No cloth reset");
                check(!UI::DrawBreakout(game, 3, 10, false, false, 0.0f), "No level change");
            });
        check(elapsed == 0.25f, "Paused state unchanged");

        UI::SSAOSettings first, second;
        first.mode = 1;
        frame(
            [&]
            {
                UI::DrawSSAO(first);
                UI::DrawSSAODepth(second);
            });
        check(first.mode == 1 && second.mode == 4, "Independent settings for the two SSAO lessons");
    }
} // namespace

int main()
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.DisplaySize = {1024, 768};
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;

    checkTweakUI();
    checkLights();
    checkRequests();

    ImGui::DestroyContext();
    return failures == 0 ? 0 : 1;
}
