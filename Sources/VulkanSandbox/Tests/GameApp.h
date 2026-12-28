#pragma once
#include "GameScene.h"
#include "SandboxCommon/UI/Game.h"

namespace Eugenix::Vulkan::Tutorial
{
    class GameApp final : public RasterLesson
    {
      public:
        GameApp(const char* title, int frames, float localShadows = 1.f)
            : RasterLesson(title, frames), initialShadows(localShadows)
        {
            _config.window = {title, 1440, 900};
            _config.debug.showRenderStats = false;
            _config.vulkan.demoteToHelper = true;
            _reload.bistro = true;
            localShadowBinding = true;
            uniformBytesPerDraw = sizeof(SceneRenderer::Params);
        }

      private:
        Sandbox::Range::Controls controlsState;
        SceneRenderer renderer;
        InstancedScene scene;
        SceneDrawStats draws;
        Texture* sunDepth{};
        const float initialShadows;
        float exposure = .93f;
        bool showLighting{};

        Result<> prepareSample() override
        {
            auto box = Geometry::CreateBox();
            auto sphere = Geometry::CreateSphere(12, 6, .5f);
            if (!box || !sphere)
                return fail(ErrorKind::Asset, "Could not create Game geometry");

            Assets::Gltf::Scene source;
            source.meshes.push_back(std::move(*box));
            source.meshes.push_back(GameScene::plate());
            source.meshes.push_back(std::move(*sphere));
            GameScene::palette(source);
            // Reserve stable slots for the shared simulation, including its impact pools.
            // Neither a shot nor a new wave requires another geometry upload.
            const auto& game = controlsState.game;
            for (size_t i = 0; i < game.frame.boxes.size(); ++i)
            {
                source.nodes.push_back({"Range " + std::to_string(i), std::nullopt, mat4(1), mat4(1)});
                source.instances.push_back({i, GameScene::Block, GameScene::Steel});
            }
            EX_TRY(renderer.uploadGltf(*this, scene, source));
            EX_ASSIGN(sunDepth, texture({1024,1024}, VK_FORMAT_D32_SFLOAT));
            scene.localShadowStrength = initialShadows;
            scene.cacheShadows = true;
            using Light = InstancedScene::LocalLight;
            // Keep the sources below the solid ceiling. Aim the keys across the
            // lanes, so the moving plates project onto both floor and back wall.
            scene.lights[0] = {Light::Type::Spot, {-4.9f,6.32f,1.2f}, 19.f, {1,.86f,.69f}, 235.f,
                               {-1.4f,1,-5.7f}, 22.f, 42.f};
            scene.lights[1] = {Light::Type::Spot, {4.9f,6.32f,1.2f}, 19.f, {.67f,.85f,1}, 225.f,
                               {2.7f,.9f,-5.5f}, 20.f, 39.f};
            scene.lights[2] = {Light::Type::Spot, {0,5.72f,-9.45f}, 18.f, {.2f,.74f,1}, 154.f,
                               {0,0,-1.7f}, 25.f, 52.f};
            return {};
        }

        void update(float dt) override
        {
            const auto& io = ImGui::GetIO();
            if (!io.WantCaptureKeyboard && ImGui::IsKeyPressed(ImGuiKey_F1, false))
                showLighting = !showLighting;
            controlsState.update(dt, getKeys(), {io.MousePos.x,io.MousePos.y}, {io.DisplaySize.x,io.DisplaySize.y},
                                 float(width())/height(), getMouseButtons()[GLFW_MOUSE_BUTTON_RIGHT],
                                 !io.WantCaptureMouse && ImGui::IsMouseClicked(0));
        }

        void syncScene()
        {
            const auto& game = controlsState.game;
            bool changed = false;
            for (size_t i = 0; i < scene.objects.size(); ++i)
            {
                auto& object = scene.objects[i];
                const bool visible = i < size_t(game.count);
                scene.graph.setVisible(object.node, visible);
                if (!visible)
                    continue;

                const auto& box = game.frame.boxes[i];
                const auto pose = scale(translate(mat4(1), vec3(box.center)), vec3(box.extent)*2.f);
                if (scene.graph[object.node].local != pose)
                    scene.graph.setLocal(object.node, pose);

                const auto finish = GameScene::material(box);
                const auto mesh = box.material() == Sandbox::Range::Mark ? GameScene::RoundMark :
                                  finish == GameScene::Armed || finish == GameScene::Scored ? GameScene::Plate :
                                  GameScene::Block;
                if (object.mesh != mesh || object.material != finish)
                {
                    object.mesh = mesh;
                    object.material = finish;
                    changed = true;
                }
            }
            if (changed)
                scene.invalidateBatches();

            const auto flash = game.frame.flash;
            scene.lights[3] = {InstancedScene::LocalLight::Type::Point, vec3(flash), 2.4f,
                               {1,.32f,.055f}, 2.8f * flash.w};
        }

        Result<> drawSample() override
        {
            auto& game = controlsState.game;
            game.prepare(float(width())/height());
            syncScene();
            const SceneView view{.stableVP = game.frame.vp, .eye = vec3(game.frame.eye)};
            const auto sun = normalize(vec3(-.32f,1.f,.42f));
            const vec3 center{0,3,0};
            const auto light = glm::orthoRH(-14.f,14.f,-14.f,14.f,.1f,48.f) *
                               lookAtRH(center + sun*24.f, center, vec3(0,1,0));
            clearColor(0,0,0,0);
            return renderer.forward(*this, scene, view, {sun,light}, sunDepth, draws);
        }

        Result<> present() override
        {
            Push push{};
            push.params.x = exposure;
            return fullscreen("BistroScenePresent.frag", {.textures = {result}}, push);
        }

        void sampleResources(ResourceCatalog& list) override
        {
            list.add("Game sun depth", sunDepth);
            if (auto* atlas = scene.localShadowAtlas())
                list.add("Game light shadows", atlas);
        }

        Result<> drawGui() override
        {
            controlsState.hud();
            if (!showLighting)
                return {};
            ImGui::SetNextWindowPos({16, 94}, ImGuiCond_FirstUseEver);
            if (ImGui::Begin("Game lighting [F1]", &showLighting, ImGuiWindowFlags_AlwaysAutoResize))
            {
                ImGui::SliderFloat("Exposure", &exposure, .2f, 2.f);
                ImGui::SliderFloat("Intensity", &scene.lightIntensity, 0.f, 2.f);
                ImGui::SliderFloat("Local shadows", &scene.localShadowStrength, 0.f, 1.f);
                ImGui::Text("Shadow faces %u   Draws %u   %s", scene.stats.localFaces, scene.stats.localDraws,
                            scene.stats.localReused ? "cached" : "updated");
                ImGui::Text("Camera draws %u   Triangles %u", draws.draws, draws.triangles);
            }
            ImGui::End();
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
