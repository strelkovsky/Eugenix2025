#pragma once

#include "OGLDevAssimp.h"
#include "OGLDevBaseMesh.h"
#include "OGLDevCamera.h"
#include "OGLDevCommon.h"
#include "OGLDevMath.h"
#include "OGLDevLighting.h"

#include <algorithm>
#include <imgui.h>

#include "App/SandboxApp.h"
#include "Assets/ImageLoader.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/Sampler.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/Texture2D.h"
#include "Render/OpenGL/VertexArray.h"

namespace Eugenix
{
    constexpr uint32_t SKINNED_MAX_POINT_LIGHTS = 2;
    constexpr uint32_t SKINNED_MAX_SPOT_LIGHTS = 2;
    constexpr uint32_t SKINNED_MAX_BONES = 100;

    constexpr float SKINNED_ATTEN_STEP = 0.01f;

    class OGLDevSkeletalApp final : public SandboxApp
    {
    public:
        OGLDevSkeletalApp() : SandboxApp(1920, 1080) {}

    protected:
        bool onInit() override
        {
            createGeometry();
            createShaderProgram();
            createTextures();
            createSamplers();

            Render::OpenGL::Commands::Clear(0.3f, 0.3f, 0.3f);
            // когда у вас есть замкнута€ поверхность, нужно включить отбраковку граней, чтобы включить
            // только внешние части поверхностей, а не треугольники, которые направлены внутрь.
            // треугольники, направленные вперед, должны быть отрисованы по часовой стрелке (???).
            glEnable(GL_CULL_FACE);
            glFrontFace(GL_CCW);
            glCullFace(GL_BACK);

            glEnable(GL_DEPTH_TEST);

            dirLight.ambientIntensity = 0.05f;
            dirLight.diffuseIntensity = 0.3f;
            dirLight.worldDirection = glm::vec3(1.0f, 0.0f, 0.0f);
            dirLight.color = glm::vec3(1.0f, 1.0f, 1.0f);

            pointLights[0].ambientIntensity = 0.5f;
            pointLights[0].diffuseIntensity = 1.0f;
            pointLights[0].color = glm::vec3(1.0f, 1.0f, 1.0f);
            pointLights[0].attenuation.linear = 0.2f;
            pointLights[0].attenuation.exp = 0.0f;

            pointLights[1].diffuseIntensity = 1.0f;
            pointLights[1].color = glm::vec3(1.0f, 0.0f, 0.0f);
            pointLights[1].attenuation.linear = 0.0f;
            pointLights[1].attenuation.exp = 0.2f;

            spotLights[0].diffuseIntensity = 1.0f;
            spotLights[0].color = glm::vec3(1.0f, 0.0f, 0.0f);
            spotLights[0].attenuation.linear = 0.01f;
            spotLights[0].cutoff = 20.0f;

            spotLights[1].diffuseIntensity = 1.0f;
            spotLights[1].color = glm::vec3(0.0f, 0.0f, 1.0f);
            spotLights[1].attenuation.linear = 0.03f;
            spotLights[1].cutoff = 30.0f;

            StartTimeMillis = GetTickCount();

            return true;
        }

        void onUpdate(float deltaTime) override
        {
            if (_animateLights)
            {
                _time += deltaTime;
            }

            AngleInRadians += deltaTime * DeltaSign;
            if ((Loc >= 0.5f) || (Loc <= -0.4f))
                DeltaSign *= -1;

            //WorldTransform& worldTransform = _mesh2.GetWorldTransform();
            //worldTransform.SetRotation(0.0f, AngleInRadians, 0.0f);

            PersProjInfo perspInfo = { 45.0f, width(), height(), 0.1f, 100.0f };
            projection = Perspective(perspInfo);

            pointLights[0].worldPosition.x = -2.5f;
            pointLights[0].worldPosition.y = sinf(_time) * 4 + 4;
            pointLights[0].worldPosition.z = 0.0f;

            pointLights[1].worldPosition.x = 2.5f;
            pointLights[1].worldPosition.y = sinf(_time) * 4 + 4;
            pointLights[1].worldPosition.z = 0.0f;

            _cameraController.ProcessKeyboard(WindowHandle(), _camera, deltaTime);

            spotLights[0].worldPosition = _camera.GetPosition();
            spotLights[0].worldDirection = _camera.GetForward();

            spotLights[1].worldPosition = glm::vec3(0.0f, 1.0f, 0.0f);
            spotLights[1].worldDirection = glm::vec3(0.0f, -1.0f, 0.0f);
        }

        void uploadDirectionalLight(const Eugenix::Render::OpenGL::ShaderProgram& shaderProgram, WorldTransform& worldTransform)
        {
            shaderProgram.SetUniform("gDirectionalLight.Base.Color", dirLight.color);
            const bool enabled = _lightMode == 0 || _lightMode == 1;
            shaderProgram.SetUniform("gDirectionalLight.Base.AmbientIntensity", enabled ? dirLight.ambientIntensity : 0.0f);
            shaderProgram.SetUniform("gDirectionalLight.Base.DiffuseIntensity", enabled ? dirLight.diffuseIntensity : 0.0f);
            shaderProgram.SetUniform("gDirectionalLight.Direction", glm::normalize(dirLight.worldDirection));
        }

        void uploadMaterial(const OGLDevMaterial& material, const Eugenix::Render::OpenGL::ShaderProgram& shaderProgram)
        {
            shaderProgram.SetUniform("gMaterial.AmbientColor", material.ambientColor);
            shaderProgram.SetUniform("gMaterial.DiffuseColor", material.diffuseColor);
            shaderProgram.SetUniform("gMaterial.SpecularColor", material.specularColor);
            shaderProgram.SetUniform("gMaterial.Shininess", 32.0f);
        }

        void uploadPointLights(const Eugenix::Render::OpenGL::ShaderProgram& shaderProgram, WorldTransform& worldTransform)
        {
            const int numLights = (_lightMode == 0 || _lightMode == 2) ? SKINNED_MAX_POINT_LIGHTS : 0;
            shaderProgram.SetUniform("gNumPointLights", numLights);

            for (int i = 0; i < numLights; i++)
            {
                char Name[128];
                memset(Name, 0, sizeof(Name));

                sprintf_s(Name, sizeof(Name), "gPointLights[%d].Base.Color", i);
                shaderProgram.SetUniform(Name, pointLights[i].color);

                sprintf_s(Name, sizeof(Name), "gPointLights[%d].Base.AmbientIntensity", i);
                shaderProgram.SetUniform(Name, pointLights[i].ambientIntensity);

                sprintf_s(Name, sizeof(Name), "gPointLights[%d].Base.DiffuseIntensity", i);
                shaderProgram.SetUniform(Name, pointLights[i].diffuseIntensity);

                sprintf_s(Name, sizeof(Name), "gPointLights[%d].WorldPos", i);
                shaderProgram.SetUniform(Name, pointLights[i].worldPosition);

                sprintf_s(Name, sizeof(Name), "gPointLights[%d].Atten.Constant", i);
                shaderProgram.SetUniform(Name, pointLights[i].attenuation.constant);

                sprintf_s(Name, sizeof(Name), "gPointLights[%d].Atten.Linear", i);
                shaderProgram.SetUniform(Name, pointLights[i].attenuation.linear);

                sprintf_s(Name, sizeof(Name), "gPointLights[%d].Atten.Exp", i);
                shaderProgram.SetUniform(Name, pointLights[i].attenuation.exp);;
            }
        }

        void uploadSpotLights(const Eugenix::Render::OpenGL::ShaderProgram& shaderProgram, WorldTransform& worldTransform)
        {
            const int numSpots = (_lightMode == 0 || _lightMode == 3) ? SKINNED_MAX_SPOT_LIGHTS : 0;
            shaderProgram.SetUniform("gNumSpotLights", numSpots);
            for (int i = 0; i < numSpots; i++)
            {
                //spotLights[i].CalcLocalDirectionAndPosition(worldTransform);

                char Name[128];
                memset(Name, 0, sizeof(Name));

                sprintf_s(Name, sizeof(Name), "gSpotLights[%d].Base.Base.Color", i);
                shaderProgram.SetUniform(Name, spotLights[i].color);

                sprintf_s(Name, sizeof(Name), "gSpotLights[%d].Base.Base.AmbientIntensity", i);
                shaderProgram.SetUniform(Name, spotLights[i].ambientIntensity);

                sprintf_s(Name, sizeof(Name), "gSpotLights[%d].Base.Base.DiffuseIntensity", i);
                shaderProgram.SetUniform(Name, spotLights[i].diffuseIntensity);

                sprintf_s(Name, sizeof(Name), "gSpotLights[%d].Base.WorldPos", i);
                shaderProgram.SetUniform(Name, spotLights[i].worldPosition);

                sprintf_s(Name, sizeof(Name), "gSpotLights[%d].Direction", i);
                shaderProgram.SetUniform(Name, glm::normalize(spotLights[i].worldDirection));

                sprintf_s(Name, sizeof(Name), "gSpotLights[%d].Cutoff", i);
                const float cutoff = std::cos(glm::radians(spotLights[i].cutoff));
                shaderProgram.SetUniform(Name, cutoff);

                sprintf_s(Name, sizeof(Name), "gSpotLights[%d].Base.Atten.Constant", i);
                shaderProgram.SetUniform(Name, spotLights[i].attenuation.constant);

                sprintf_s(Name, sizeof(Name), "gSpotLights[%d].Base.Atten.Linear", i);
                shaderProgram.SetUniform(Name, spotLights[i].attenuation.linear);

                sprintf_s(Name, sizeof(Name), "gSpotLights[%d].Base.Atten.Exp", i);
                shaderProgram.SetUniform(Name, spotLights[i].attenuation.exp);
            }
        }

        void uploadPerObjectUniforms(BasicMesh& mesh, const Eugenix::Render::OpenGL::ShaderProgram& shaderProgram, WorldTransform& worldTransform, const glm::mat4& mvp)
        {
            const glm::mat4 world = worldTransform.GetMatrix();
            const glm::mat3 normalMatrix = glm::transpose(glm::inverse(glm::mat3(world)));

            shaderProgram.SetUniform("gWorld", world);
            shaderProgram.SetUniform("gMVP", mvp);
            shaderProgram.SetUniform("gNormalMatrix", normalMatrix);

            shaderProgram.SetUniform("gViewPos", _camera.GetPosition());

            uploadDirectionalLight(shaderProgram, worldTransform);
            uploadMaterial(mesh.GetMaterial(), shaderProgram);
            uploadPointLights(shaderProgram, worldTransform);
            uploadSpotLights(shaderProgram, worldTransform);
        }

        void renderMesh(BasicMesh& mesh, const glm::vec3& position, const glm::vec3& rotation, float scale)
        {
            WorldTransform& worldTransform = mesh.GetWorldTransform();

            worldTransform.SetScale(scale);
            worldTransform.SetPosition(position);
            worldTransform.SetRotation(rotation.x, rotation.y, rotation.z);

            const auto view = _camera.GetViewMatrix();
            const auto mvp = projection * view * worldTransform.GetMatrix();

            uploadPerObjectUniforms(mesh, _shaderProgram, worldTransform, mvp);

            mesh.Render();
        }

        void uploadBones(SkinnedMesh& mesh)
        {
            long long CurrentTimeMillis = GetTickCount();
            float AnimationTimeSec = ((float)(CurrentTimeMillis - StartTimeMillis)) / 1000.0f;

            char Name[128];
            memset(Name, 0, sizeof(Name));

            std::vector<glm::mat4> transforms;
            mesh.GetBoneTransforms(AnimationTimeSec, transforms);

            for (uint32_t i = 0; i < transforms.size(); i++)
            {
                char Name[128];
                memset(Name, 0, sizeof(Name));

                sprintf_s(Name, sizeof(Name), "gBones[%d]", i);

                //assert(Index < MAX_BONES);
                if (i >= SKINNED_MAX_BONES)
                {
                    return;
                }

                _skinnedShaderProgram.SetUniform(Name, transforms[i]);
            }
        }

        void uploadPerObjectUniforms(SkinnedMesh& mesh, const Eugenix::Render::OpenGL::ShaderProgram& shaderProgram, WorldTransform& worldTransform, const glm::mat4& mvp)
        {
            const glm::mat4 world = worldTransform.GetMatrix();
            const glm::mat3 normalMatrix = glm::transpose(glm::inverse(glm::mat3(world)));

            shaderProgram.SetUniform("gWorld", world);
            shaderProgram.SetUniform("gMVP", mvp);
            shaderProgram.SetUniform("gNormalMatrix", normalMatrix);

            shaderProgram.SetUniform("gViewPos", _camera.GetPosition());
            shaderProgram.SetUniform("gDebugNormals", _showNormals);

            uploadDirectionalLight(shaderProgram, worldTransform);
            uploadPointLights(shaderProgram, worldTransform);
            uploadSpotLights(shaderProgram, worldTransform);
            uploadBones(mesh);
        }

        void renderMesh(SkinnedMesh& mesh, const glm::vec3& position, const glm::vec3& rotation, float scale)
        {
            WorldTransform& worldTransform = mesh.GetWorldTransform();

            worldTransform.SetScale(scale);
            worldTransform.SetPosition(position);
            worldTransform.SetRotation(rotation.x, rotation.y, rotation.z);

            const auto view = _camera.GetViewMatrix();
            const auto mvp = projection * view * worldTransform.GetMatrix();

            uploadPerObjectUniforms(mesh, _skinnedShaderProgram, worldTransform, mvp);

            mesh.Render(_skinnedShaderProgram);
        }

        void onRender() override
        {
            Render::OpenGL::Commands::Viewport(0, 0, width(), height());
            Render::OpenGL::Commands::Clear(Render::ClearFlags::Color | Render::ClearFlags::Depth);

            _modelSampler.Bind(0);
            _modelSampler.Bind(1);

            _shaderProgram.Bind();
            {
                renderMesh(_mesh, { -0.2f, 0.0f, 0.0f }, { 0.0f, AngleInRadians, 0.0f }, 0.5f);
                renderMesh(_mesh2, { 0.3f, 0.0f, 0.0f }, {}, 0.005f);
                renderMesh(_mesh3, { 0.0f, -0.5f, 0.0f }, {}, 1.0f);
                //renderMesh(_mesh4, { 0.0f, -0.5f, 0.0f }, {}, 0.5f);
                renderMesh(_mesh5, { 0.0f, -0.5f, 0.0f }, {}, 0.5f);
                renderMesh(_lightMesh, pointLights[0].worldPosition, {}, 0.5f);
                renderMesh(_lightMesh, pointLights[1].worldPosition, {}, 0.5f);

                renderMesh(_skinnedMesh2, { 1.0f, 0.0f, 0.0f }, { glm::radians(-45.0f), 0.0f, 0.0f }, 0.01f);
            }

            _skinnedShaderProgram.Bind();
            {
                renderMesh(_skinnedMesh, { -1.0f, 0.0f, 0.0f }, { glm::radians(45.0f), 0.0f, 0.0f }, 0.01f);
            }
        }

        void onKeyHandle(int key, int code, int action, int mode) override
        {
            if (action == GLFW_PRESS)
            {
                switch (key)
                {
                case GLFW_KEY_5:
                    _lightMode = (_lightMode + 1) % 4;
                    break;

                case GLFW_KEY_6:
                    _showNormals = !_showNormals;
                    break;

                case GLFW_KEY_7:
                    _camera = Camera3(glm::vec3(-1.0f, 0.6f, 3.0f));
                    _cameraController.ResetMouseTracking();
                    break;

                case GLFW_KEY_8:
                    _animateLights = !_animateLights;
                    break;

                case GLFW_KEY_1:
                    pointLights[0].attenuation.linear += SKINNED_ATTEN_STEP;
                    pointLights[1].attenuation.linear += SKINNED_ATTEN_STEP;
                    break;

                case GLFW_KEY_2:
                    pointLights[0].attenuation.linear = std::max(0.0f, pointLights[0].attenuation.linear - SKINNED_ATTEN_STEP);
                    pointLights[1].attenuation.linear = std::max(0.0f, pointLights[1].attenuation.linear - SKINNED_ATTEN_STEP);
                    break;

                case GLFW_KEY_3:
                    pointLights[0].attenuation.exp += SKINNED_ATTEN_STEP;
                    pointLights[1].attenuation.exp += SKINNED_ATTEN_STEP;
                    break;

                case GLFW_KEY_4:
                    pointLights[0].attenuation.exp = std::max(0.0f, pointLights[0].attenuation.exp - SKINNED_ATTEN_STEP);
                    pointLights[1].attenuation.exp = std::max(0.0f, pointLights[1].attenuation.exp - SKINNED_ATTEN_STEP);
                    break;

                }
            }
        }

        void onMouseHandle(double xPos, double yPos) override
        {
            //_camera.ProceedMouse(xPos, yPos);
            // TODO : перенести в Update(?) после того, как будет выделен модуль Platform с инпутом.
            _cameraController.ProcessMouse(_camera, xPos, yPos);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(450.0f, 145.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev: Skeletal Lighting");
            const char* modes[] = { "All lights", "Directional", "Point", "Spot" };
            ImGui::Text("5: light mode: %s", modes[_lightMode]);
            ImGui::Text("6: world normals: %s", _showNormals ? "on" : "off");
            ImGui::Text("7: focus model | 8: light motion: %s", _animateLights ? "on" : "paused");
            ImGui::TextUnformatted("WASD / Q,E: move; mouse: look.");
            ImGui::End();
        }

        void onCleanup() override
        {
            _mesh.Destroy(); _mesh2.Destroy(); _mesh3.Destroy(); _mesh4.Destroy(); _mesh5.Destroy();
            _lightMesh.Destroy(); _skinnedMesh.Destroy(); _skinnedMesh2.Destroy();
            _shaderProgram.Destroy(); _skinnedShaderProgram.Destroy(); _modelSampler.Destroy();
        }

    private:
        void createGeometry()
        {
            _mesh.LoadMesh("models/ceramic_vase/antique_ceramic_vase.obj");
            _mesh2.LoadMesh("models/spider/spider.obj");
            _mesh3.LoadMesh("models/box_terrain/box_terrain.obj");
            // этот меш почему-то не загружаетс€, хот€ в импортере указана триангул€ци€.
            //_mesh4.LoadMesh("models/vintage_grandfather_clock/vintage_grandfather_clock.obj");
            _mesh5.LoadMesh("models/vintage_wooden_drawer/vintage_wooden_drawer.obj");
            _lightMesh.LoadMesh("models/barrel/wine_barrel_01_4k.obj");

            if (!_skinnedMesh.LoadMesh("models/boblampclean.md5mesh") || !_skinnedMesh2.LoadMesh("models/boblampclean.md5mesh"))
                throw std::runtime_error("Failed to load skeletal sample model");
            if (_skinnedMesh.NumBones() > SKINNED_MAX_BONES)
                throw std::runtime_error("Model exceeds shader bone limit");

            const auto& m = _skinnedMesh2.GetMaterial();
            printf("ambient  = %f %f %f\n", m.ambientColor.x, m.ambientColor.y, m.ambientColor.z);
            printf("diffuse  = %f %f %f\n", m.diffuseColor.x, m.diffuseColor.y, m.diffuseColor.z);
            printf("specular = %f %f %f\n", m.specularColor.x, m.specularColor.y, m.specularColor.z);
        }

        void createShaderProgram()
        {
            _shaderProgram = MakeProgramFromFiles("Shaders/phong-lighting4-spot-lights-world-space.vert", "Shaders/phong-lighting4-spot-lights-world-space.frag");
            _skinnedShaderProgram = MakeProgramFromFiles("../../Sources/OpenGLSandbox/Shaders/skinned-world-space.vert", "../../Sources/OpenGLSandbox/Shaders/skinned-world-space.frag");
            _skinnedShaderProgram.SetUniform("gSampler", 0);
            _skinnedShaderProgram.SetUniform("gSamplerSpecularExponent", 1);
        }

        void createTextures()
        {
        }

        void createSamplers()
        {
            _modelSampler.Create();
            _modelSampler.Parameter(Render::TextureParam::MinFilter, Render::TextureFilter::Linear);
            _modelSampler.Parameter(Render::TextureParam::MagFilter, Render::TextureFilter::Linear);
            _modelSampler.Parameter(Render::TextureParam::WrapS, Render::TextureWrapping::Repeat);
            _modelSampler.Parameter(Render::TextureParam::WrapT, Render::TextureWrapping::Repeat);
        }

        Render::OpenGL::ShaderProgram _shaderProgram;
        Render::OpenGL::ShaderProgram _skinnedShaderProgram;

        Render::OpenGL::Sampler _modelSampler;

        float Scale = 0.5f;
        float AngleInRadians = 0.0f;
        float Loc = 0.0f;
        float DeltaSign = 1.0f;

        Assets::ImageLoader _imageLoader{};

        glm::mat4 projection{ 1.0f };
        // цель view-преобразовани€ - переместить все объекты в world вместе с камерой так,
        // чтобы камера находилась в начале координат и смотрела вдоль положительной оси Z.
        // камера также должна быть параллельна земле.
        //glm::mat4 view{ 1.0f };
        Camera3 _camera;
        CameraController _cameraController;
        //FreeLookCameraController _cameraController;

        DirectionalLight dirLight;
        PointLight pointLights[SKINNED_MAX_POINT_LIGHTS];
        SpotLight spotLights[SKINNED_MAX_SPOT_LIGHTS];

        BasicMesh _mesh;
        BasicMesh _mesh2;
        BasicMesh _mesh3;
        BasicMesh _mesh4;
        BasicMesh _mesh5;

        //ƒл€ визуализации самих ламп лучше потом сделать отдельный простой unlit shader, иначе Умодель лампы освещаетс€ сама собойФ, что немного путает картину.
        BasicMesh _lightMesh;

        SkinnedMesh _skinnedMesh;
        BasicMesh _skinnedMesh2;

        long long StartTimeMillis = 0;

        float _time = 0.0f;
        int _lightMode = 0;
        bool _showNormals = false;
        bool _animateLights = true;
    };
}
