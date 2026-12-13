#pragma once
#include "Tutorials/EnvironmentApp.h"
namespace Eugenix::Vulkan::Tutorial
{
    class LearnOpenGLAppBase : public EnvironmentApp
    {
      protected:
        LearnOpenGLAppBase(const char* title, int variant, int frames)
            : EnvironmentApp(title, variant, frames)
        {
            _config.vulkan.features.fillModeNonSolid = true;
        }
        enum class LightType : int
        {
            Directional = 0,
            Point = 1,
            Spot = 2
        };

        struct Light
        {
            LightType type;

            // directional
            glm::vec3 direction;
            // point & spot
            glm::vec3 position;

            glm::vec3 ambient;
            glm::vec3 diffuse;
            glm::vec3 specular;

            // point
            float constant;
            float linear;
            float quadratic;

            // Spot
            float cutOff;
            float outerCutOff;
        };
        std::vector<Light> lights = {
            {
                .type = LightType::Directional,
                .direction = {-0.2f, -1.0f, -0.3f},
                .ambient = {0.1f, 0.1f, 0.1f},
                .diffuse = {0.4f, 0.4f, 0.4f},
                .specular = {0.5f, 0.5f, 0.5f},
            },
            {.type = LightType::Spot,
             .direction = {0, 0, -1},
             .position = {0, 0, 4},
             .ambient = {0.0f, 0.0f, 0.0f},
             .diffuse = {1.0f, 1.0f, 1.0f},
             .specular = {1.0f, 1.0f, 1.0f},
             .constant = 1.0f,
             .linear = 0.09f,
             .quadratic = 0.032f,
             .cutOff = glm::cos(glm::radians(12.5f)),
             .outerCutOff = glm::cos(glm::radians(15.0f))},
            {.type = LightType::Point,
             .position = {0.7f, 0.2f, 2.0f},
             .ambient = {0.05f, 0.05f, 0.05f},
             .diffuse = {0.8f, 0.8f, 0.8f},
             .specular = {1.0f, 1.0f, 1.0f},
             .constant = 1.0f,
             .linear = 0.09f,
             .quadratic = 0.032f},
            {.type = LightType::Point,
             .position = {2.3f, -3.3f, -4.0f},
             .ambient = {0.05f, 0.05f, 0.05f},
             .diffuse = {0.0f, 0.0f, 0.0f},
             .specular = {1.0f, 1.0f, 1.0f},
             .constant = 1.0f,
             .linear = 0.09f,
             .quadratic = 0.032f},
            {.type = LightType::Point,
             .position = {-4.0f, 2.0f, -12.0f},
             .ambient = {0.05f, 0.05f, 0.05f},
             .diffuse = {0.0f, 0.0f, 1.0f},
             .specular = {1.0f, 1.0f, 1.0f},
             .constant = 1.0f,
             .linear = 0.09f,
             .quadratic = 0.032f},
            {.type = LightType::Point,
             .position = {0.0f, 0.0f, -3.0f},
             .ambient = {0.05f, 0.05f, 0.05f},
             .diffuse = {1.0f, 0.0f, 0.0f},
             .specular = {1.0f, 1.0f, 1.0f},
             .constant = 1.0f,
             .linear = 0.09f,
             .quadratic = 0.032f},
        };
        int _selectedLightIndex{};
        bool locked = true, wireframe{};
        Buffer* lightBuffer{};

        virtual void sceneControls() {}
        void editLights()
        {

            ImGui::SetNextWindowPos({60, 60}, ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSize({350, 315}, ImGuiCond_FirstUseEver);
            ImGui::Begin("Light Control");

            int lightCount = std::max(1, (int)lights.size());
            ImGui::SliderInt("Select Light", &_selectedLightIndex, 0, lightCount - 1);

            static const char* light_types[] = {"Directional", "Point", "Spot"};

            auto& selectedLight = lights[_selectedLightIndex];

            int type = static_cast<int>(selectedLight.type);
            if (ImGui::Combo("Light Type", &type, light_types, IM_ARRAYSIZE(light_types)))
                selectedLight.type = static_cast<LightType>(type);

            if (selectedLight.type == LightType::Directional || selectedLight.type == LightType::Spot)
            {
                ImGui::SliderFloat3("Direction", &selectedLight.direction.x, -1.0f, 1.0f);
                if (length(selectedLight.direction) > .0001f)
                    selectedLight.direction = normalize(selectedLight.direction);
            }

            if (selectedLight.type == LightType::Point || selectedLight.type == LightType::Spot)
            {
                ImGui::SliderFloat3("Position", &selectedLight.position.x, -10.0f, 10.0f);
            }

            ImGui::ColorEdit3("Ambient", &selectedLight.ambient.x);
            ImGui::ColorEdit3("Diffuse", &selectedLight.diffuse.x);
            ImGui::ColorEdit3("Specular", &selectedLight.specular.x);

            if (selectedLight.type == LightType::Point)
            {
                ImGui::SliderFloat("Constant", &selectedLight.constant, 0.5f, 2.0f);
                ImGui::SliderFloat("Linear", &selectedLight.linear, 0.001f, 0.2f);
                ImGui::SliderFloat("Quadratic", &selectedLight.quadratic, 0.0001f, 0.1f);
            }

            if (selectedLight.type == LightType::Spot)
            {
                ImGui::SliderFloat("CutOff", &selectedLight.cutOff, 0.0f, glm::pi<float>());
            }

            sceneControls();
            ImGui::End();
        }

        vec3 updateCamera(ImGuiIO& io) override
        {
            auto window = _window.GetGLFWWindow();
            if (ImGui::IsKeyPressed(ImGuiKey_F1, false))
            {
                locked = !locked;
                glfwSetInputMode(window, GLFW_CURSOR, locked ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
            }
            if (ImGui::IsKeyPressed(ImGuiKey_Tab, false))
                wireframe = !wireframe;
            vec3 eye = cameraPosition;
            if (locked || (!io.WantCaptureMouse && ImGui::IsMouseDown(1)))
            {
                yaw += radians(io.MouseDelta.x * .1f);
                pitch = clamp(pitch - radians(io.MouseDelta.y * .1f), -1.55f, 1.55f);
            }
            vec3 front(cos(yaw) * cos(pitch), sin(pitch), sin(yaw) * cos(pitch));
            if (!io.WantCaptureKeyboard)
            {
                auto axis = [&](int a, int b)
                { return float(glfwGetKey(window, a) - glfwGetKey(window, b)); };
                eye += 2.5f * io.DeltaTime *
                       (front * axis(GLFW_KEY_W, GLFW_KEY_S) +
                        normalize(cross(front, vec3(0, 1, 0))) * axis(GLFW_KEY_D, GLFW_KEY_A));
            }
            cameraPosition = eye;
            focus = eye + front;
            return eye;
        }
        vec3 cameraPosition{0, 0, 4};
        Result<> updateLights()
        {
            auto span = lightBuffer->mapped<vec4>();
            if (!span)
                return std::unexpected(span.error());
            auto data = *span;
            int i = 0;
            for (auto& lamp : lights)
            {
                if (lamp.type == LightType::Point)
                {
                    lamp.position.x = 1.f + sin(elapsed) * 2.f;
                    lamp.position.y = sin(elapsed * .5f);
                }
                else if (lamp.type == LightType::Spot)
                {
                    lamp.position = vec3(scene.eye);
                    lamp.direction = normalize(focus - lamp.position);
                }
                data[i++] = vec4(lamp.position, float(lamp.type));
                data[i++] = vec4(lamp.direction, lamp.cutOff);
                data[i++] = vec4(lamp.ambient, lamp.outerCutOff);
                data[i++] = vec4(lamp.diffuse, lamp.constant);
                data[i++] = vec4(lamp.specular, lamp.linear);
                data[i++] = vec4(lamp.quadratic, 0, 0, 0);
            }
            return {};
        }

        Result<> prepareScene()
        {
            background = {{.1f, .1f, .1f, 1}};
            EX_ASSIGN(cube, mesh(box()));
            EX_ASSIGN(floorMesh, mesh(floorVertices()));
            EX_ASSIGN(plane, mesh(quad({0, 0, 0}, {1, 0, 0}, {0, 1, 0})));
            auto root = fs::path(SANDBOX_ASSETS);
            auto textures = root / "Textures";

            {
                EX_ASSIGN(container, loadMap(textures / "container2.png", true));
                EX_ASSIGN(specular, loadMap(textures / "container2_specular.png", false));
                EX_ASSIGN(floorMap, loadMap(textures / "metal.png", true));
                floorMap->repeat = container->repeat = specular->repeat = true;
            }

            auto folder = root / "Models/nanosuit";

            {
                Model model;
                auto verticesResult = model.load(folder / "nanosuit.obj", false);
                if (!verticesResult)
                    return std::unexpected(std::move(verticesResult.error()));
                auto vertices = std::move(*verticesResult);
                for (unsigned i = 0; i < model.source->mNumMeshes; ++i)
                {
                    auto material = model.source->mMeshes[i]->mMaterialIndex;
                    aiString textureName;
                    auto texture = container;
                    if (model.source->mMaterials[material]->GetTexture(aiTextureType_DIFFUSE, 0,
                                                                       &textureName) == AI_SUCCESS &&
                        fileExists(folder / textureName.C_Str()))
                        EX_ASSIGN(texture, loadMap(folder / textureName.C_Str(), true, true));
                    auto highlight = specular;
                    if (model.source->mMaterials[material]->GetTexture(aiTextureType_SPECULAR, 0,
                                                                       &textureName) == AI_SUCCESS &&
                        fileExists(folder / textureName.C_Str()))
                        EX_ASSIGN(highlight, loadMap(folder / textureName.C_Str(), false, true));
                    Vertices part;
                    for (const auto& v : vertices)
                        if (unsigned(v.uv.z) == i)
                            part.push_back(v);
                    if (!part.empty())
                    {
                        Buffer* geometry{};
                        EX_ASSIGN(geometry, mesh(part));
                        suit.push_back({geometry, texture, highlight});
                    }
                }
            }
            EX_ASSIGN(lightBuffer, frameStorage(lights.size() * 6 * sizeof(vec4)));
            glfwSetInputMode(_window.GetGLFWWindow(), GLFW_CURSOR, GLFW_CURSOR_DISABLED);

            yaw = -glm::half_pi<float>();
            pitch = 0;

            fov = 45;
            return {};
        }

        Result<> drawScene(Program p = {})
        {
            EX_TRY(updateLights());
            p.wire = wireframe;
            p.fragment = "lights.frag";
            static const glm::vec3 cubePositions[] = {
                glm::vec3(0.0f, 0.0f, 0.0f),    glm::vec3(2.0f, 5.0f, -15.0f),
                glm::vec3(-1.5f, -2.2f, -2.5f), glm::vec3(-3.8f, -2.0f, -12.3f),
                glm::vec3(2.4f, -0.4f, -3.5f),  glm::vec3(-1.7f, 3.0f, -7.5f),
                glm::vec3(1.3f, -2.0f, -2.5f),  glm::vec3(1.5f, 2.0f, -2.5f),
                glm::vec3(1.5f, 0.2f, -1.5f),   glm::vec3(-1.3f, 1.0f, -1.5f)};
            auto suitStencil = p.stencil;
            p.stencil = Stencil::None;
            for (int i = 0; i < 10; ++i)
            {
                auto angle = i % 3 == 0 ? elapsed * 25.f : 20.f * i;
                auto transform = glm::rotate(translate(mat4(1), cubePositions[i]), radians(angle),
                                             normalize(vec3(1, .3f, .5f)));
                EX_TRY(object(cube, transform, vec4(1), 0, p,
                              {.instances = lightBuffer, .textures = {container, specular}}));
            }
            p.stencil = suitStencil;
            for (auto [shape, texture, highlight] : suit)
                EX_TRY(object(shape, scale(mat4(1), vec3(.1f)), vec4(1), 0, p,
                              {.instances = lightBuffer, .textures = {texture, highlight}}));
            for (auto& lamp : lights)
                if (lamp.type == LightType::Point)
                    EX_TRY(object(cube, world(lamp.position, vec3(.2f)), vec4(lamp.diffuse, 1), 2));
            p.stencil = Stencil::None;
            EX_TRY(object(floorMesh, mat4(1), vec4(1), 1, p,
                          {.instances = lightBuffer, .textures = {floorMap, specular}}));
            return {};
        }

        struct SuitPart
        {
            Buffer* shape;
            Texture* albedo;
            Texture* highlight;
        };
        std::vector<SuitPart> suit;
        Texture *container{}, *specular{}, *floorMap{};
    };
} // namespace Eugenix::Vulkan::Tutorial
