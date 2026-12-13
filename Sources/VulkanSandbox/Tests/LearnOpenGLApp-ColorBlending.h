#pragma once
#include "LearnOpenGLApp-Base.h"

namespace Eugenix::Vulkan::Tutorial
{
    class LearnOpenGLColorBlendingApp final : public LearnOpenGLAppBase
    {
      public:
        LearnOpenGLColorBlendingApp(const char* title, int frames)
            : LearnOpenGLAppBase(title, LearnBlending, frames)
        {
        }

      private:
        void prepareSample() override
        {
            prepareScene();
            windowMap = loadMap(fs::path(SANDBOX_ASSETS) / "Textures/blending_transparent_window.png", true);
        }

        void drawSample() override
        {
            begin({color}, depth);
            drawScene();
            Program p{"mesh.vert", "lights.frag"};
            p.blend = Blend::Alpha;
            p.depthWrite = false;
            std::array<vec3, 5> panes = {vec3(-1.5f, 0, -.48f), vec3(1.5f, 0, .51f), vec3(0, 0, .7f),
                                         vec3(-.3f, 0, -2.3f), vec3(.5f, 0, -.6f)};
            if (enabled)
                std::sort(panes.begin(), panes.end(), [&](vec3 a, vec3 b)
                          { return glm::distance(a, vec3(scene.eye)) > glm::distance(b, vec3(scene.eye)); });
            for (auto center : panes)
                object(plane, world(center + vec3(.5f, 0, 0), vec3(.5f)), vec4(1), 0, p,
                       {.instances = lightBuffer, .textures = {windowMap, specular}});
            end();
        }

        void drawGui() override
        {
            editLights();
        }
        void sceneControls() override
        {

            toggle("Sort transparent panes");
        }

        Texture* windowMap{};
    };
} // namespace Eugenix::Vulkan::Tutorial
