#pragma once
#include "Tutorials/PhongScene.h"
#include "SandboxCommon/UI/OGLDev/Camera.h"
namespace Eugenix::Vulkan::Tutorial
{
    class OGLDevSkeletalApp final : public PhongScene
    {
      public:
        OGLDevSkeletalApp(const char* title, int frames) : PhongScene(title, frames, vec3(0, 0, 1), true) {}

      private:
        Actor _mesh, _mesh2, _mesh3, _mesh5, _lightMesh, _skinnedMesh, _skinnedMesh2;
        Status prepareSample() override
        {
            EX_TRY(load(_mesh, "ceramic_vase/antique_ceramic_vase.obj"));
            EX_TRY(load(_mesh2, "spider/spider.obj"));
            EX_TRY(load(_mesh3, "box_terrain/box_terrain.obj"));
            EX_TRY(load(_mesh5, "vintage_wooden_drawer/vintage_wooden_drawer.obj"));
            EX_TRY(load(_lightMesh, "barrel/wine_barrel_01_4k.obj"));
            EX_TRY(load(_skinnedMesh, "boblampclean.md5mesh", true));
            EX_TRY(load(_skinnedMesh2, "boblampclean.md5mesh"));
            return {};
        }
        Status drawSample() override
        {
            EX_TRY(startScene());
            EX_TRY(renderMesh(_mesh, {-0.2f, 0.0f, 0.0f}, {0.0f, elapsed, 0.0f}, 0.5f));
            EX_TRY(renderMesh(_mesh2, {0.3f, 0.0f, 0.0f}, {}, 0.005f));
            EX_TRY(renderMesh(_mesh3, {0.0f, -0.5f, 0.0f}, {}, 1.0f));
            EX_TRY(renderMesh(_mesh5, {0.0f, -0.5f, 0.0f}, {}, 0.5f));
            EX_TRY(renderMesh(_lightMesh, vec3(_lighting.params.points[0]), {}, 0.5f));
            EX_TRY(renderMesh(_lightMesh, vec3(_lighting.params.points[1]), {}, 0.5f));
            EX_TRY(renderMesh(_skinnedMesh2, {1.0f, 0.0f, 0.0f}, {glm::radians(-45.0f), 0.0f, 0.0f}, 0.01f));
            EX_TRY(renderMesh(_skinnedMesh, {-1.0f, 0.0f, 0.0f}, {glm::radians(45.0f), 0.0f, 0.0f}, 0.01f));
            end();
            return {};
        }
        Status drawGui() override
        {
            Sandbox::UI::DrawSkeletalLighting(_lightMode, _showNormals, _animateLights);
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
