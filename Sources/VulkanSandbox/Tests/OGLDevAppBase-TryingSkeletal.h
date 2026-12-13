#pragma once
#include "Tutorials/PhongScene.h"
namespace Eugenix::Vulkan::Tutorial
{
    class OGLDevSkeletalApp final : public PhongScene
    {
      public:
        OGLDevSkeletalApp(const char* title, int frames) : PhongScene(title, frames, vec3(0, 0, 1), true) {}

      private:
        Actor _mesh, _mesh2, _mesh3, _mesh5, _lightMesh, _skinnedMesh, _skinnedMesh2;
        void prepareSample() override
        {
            load(_mesh, "ceramic_vase/antique_ceramic_vase.obj");
            load(_mesh2, "spider/spider.obj");
            load(_mesh3, "box_terrain/box_terrain.obj");
            load(_mesh5, "vintage_wooden_drawer/vintage_wooden_drawer.obj");
            load(_lightMesh, "barrel/wine_barrel_01_4k.obj");
            load(_skinnedMesh, "boblampclean.md5mesh", true);
            load(_skinnedMesh2, "boblampclean.md5mesh");
        }
        void drawSample() override
        {
            startScene();
            renderMesh(_mesh, {-0.2f, 0.0f, 0.0f}, {0.0f, elapsed, 0.0f}, 0.5f);
            renderMesh(_mesh2, {0.3f, 0.0f, 0.0f}, {}, 0.005f);
            renderMesh(_mesh3, {0.0f, -0.5f, 0.0f}, {}, 1.0f);
            renderMesh(_mesh5, {0.0f, -0.5f, 0.0f}, {}, 0.5f);
            renderMesh(_lightMesh, vec3(_lighting.params.points[0]), {}, 0.5f);
            renderMesh(_lightMesh, vec3(_lighting.params.points[1]), {}, 0.5f);
            renderMesh(_skinnedMesh2, {1.0f, 0.0f, 0.0f}, {glm::radians(-45.0f), 0.0f, 0.0f}, 0.01f);
            renderMesh(_skinnedMesh, {-1.0f, 0.0f, 0.0f}, {glm::radians(45.0f), 0.0f, 0.0f}, 0.01f);
            end();
        }
        void drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(450.0f, 145.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev: Skeletal Lighting");
            const char* modes[] = {"All lights", "Directional", "Point", "Spot"};
            ImGui::Text("5: light mode: %s", modes[_lightMode]);
            ImGui::Text("6: world normals: %s", _showNormals ? "on" : "off");
            ImGui::Text("7: focus model | 8: light motion: %s", _animateLights ? "on" : "paused");
            ImGui::TextUnformatted("WASD / Q,E: move; mouse: look.");
            ImGui::End();
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
