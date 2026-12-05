#pragma once

#include "OGLDevBaseMesh.h"
#include "OGLDevCamera.h"
#include "OGLDevCommon.h"
#include "OGLDevMath.h"
#include "OGLDevLighting.h"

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
    constexpr uint32_t OGLDEV_MAX_POINT_LIGHTS = 2;
    constexpr uint32_t OGLDEV_MAX_SPOT_LIGHTS = 2;
    constexpr float ATTEN_STEP = 0.01f;

    class OGLDevAppBase final : public SandboxApp
    {
    public:
        OGLDevAppBase() : SandboxApp(1920, 1080) {}

    protected:
        bool onInit() override
        {
            createGeometry();
            createShaderProgram();
            createTextures();
            createSamplers();

            Render::OpenGL::Commands::Clear(0.3f, 0.3f, 0.3f);
            // когда у вас есть замкнутая поверхность, нужно включить отбраковку граней, чтобы включить
            // только внешние части поверхностей, а не треугольники, которые направлены внутрь.
            // треугольники, направленные вперед, должны быть отрисованы по часовой стрелке (???).
            glEnable(GL_CULL_FACE);
            glFrontFace(GL_CCW);
            glCullFace(GL_BACK);

            glEnable(GL_DEPTH_TEST);

            dirLight.ambientIntensity = 0.1f;
            dirLight.diffuseIntensity = 1.0f;
            dirLight.worldDirection = glm::vec3(1.0f, 0.0f, 0.0f);
            dirLight.color = glm::vec3(1.0f, 1.0f, 1.0f);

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
            spotLights[1].color = glm::vec3(1.0f, 1.0f, 1.0f);
            spotLights[1].attenuation.linear = 0.01f;
            spotLights[1].cutoff = 30.0f;

            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _time += deltaTime;

            AngleInRadians += deltaTime * DeltaSign;
            if ((Loc >= 0.5f) || (Loc <= -0.4f))
                DeltaSign *= -1;

            //WorldTransform& worldTransform = _mesh2.GetWorldTransform();
            //worldTransform.SetRotation(0.0f, AngleInRadians, 0.0f);

            PersProjInfo perspInfo = { 45.0f, width(), height(), 0.1f, 100.0f };
            projection = Perspective(perspInfo);

            pointLights[0].worldPosition.x = -5.0f;
            pointLights[0].worldPosition.y = sinf(_time) * 4 + 4;
            pointLights[0].worldPosition.z = 0.0f;

            pointLights[1].worldPosition.x = 5.0f;
            pointLights[1].worldPosition.y = sinf(_time) * 4 + 4;
            pointLights[1].worldPosition.z = 0.0f;

            _cameraController.ProcessKeyboard(WindowHandle(), _camera, deltaTime);

            spotLights[0].worldPosition = _camera.GetPosition();
            spotLights[0].worldDirection = _camera.GetForward();

            spotLights[1].worldPosition = glm::vec3(0.0f, 1.0f, 0.0f);
            spotLights[1].worldDirection = glm::vec3(0.0f, -1.0f, 0.0f);


        }

        void renderMesh(BasicMesh& mesh, const glm::vec3& position, const glm::vec3& rotation, float scale)
        {
            WorldTransform& worldTransform = mesh.GetWorldTransform();

            worldTransform.SetScale(scale);
            worldTransform.SetPosition(position);
            worldTransform.SetRotation(rotation.x, rotation.y, rotation.z);

            pointLights[0].CalcLocalPosition(worldTransform);
            pointLights[1].CalcLocalPosition(worldTransform);

            spotLights[0].CalcLocalDirectionAndPosition(worldTransform);
            spotLights[1].CalcLocalDirectionAndPosition(worldTransform);

            //glm::mat4 World = worldTransform.GetMatrix();
            //dirLight.CalcLocalDirection(World);
            dirLight.CalcLocalDirection(worldTransform);

            auto finalMatrix = projection * _camera.GetViewMatrix() * worldTransform.GetMatrix();
            _shaderProgram.SetUniform("gWorld", finalMatrix);
            _shaderProgram.SetUniform("gDirectionalLight.Base.Color", dirLight.color);
            _shaderProgram.SetUniform("gDirectionalLight.Base.AmbientIntensity", dirLight.ambientIntensity);
            _shaderProgram.SetUniform("gDirectionalLight.Base.DiffuseIntensity", dirLight.diffuseIntensity);
            _shaderProgram.SetUniform("gDirectionalLight.Direction", dirLight.GetLocalDirection());
            _shaderProgram.SetUniform("gMaterial.AmbientColor", mesh.GetMaterial().ambientColor);
            _shaderProgram.SetUniform("gMaterial.DiffuseColor", mesh.GetMaterial().diffuseColor);
            _shaderProgram.SetUniform("gMaterial.SpecularColor", mesh.GetMaterial().specularColor);

            // преобразование камеры из мирового пространства в локальное.
            glm::mat4 CameraToLocalTranslation = worldTransform.GetReversedTranslationMatrix();
            glm::mat4 CameraToLocalRotation = worldTransform.GetReversedRotationMatrix();
            glm::mat4 CameraToLocalTransformation = CameraToLocalRotation * CameraToLocalTranslation;
            glm::vec4 CameraWorldPos = glm::vec4(_camera.GetPosition(), 1.0f);
            glm::vec4 CameraLocalPos = CameraToLocalTransformation * CameraWorldPos;
            glm::vec3 CameraLocalPos3f(CameraLocalPos);
            _shaderProgram.SetUniform("Test", CameraLocalPos3f);
            _shaderProgram.SetUniform("gCameraLocalPos", CameraLocalPos3f);

            // Point lights
            auto NumLights = 2;
            _shaderProgram.SetUniform("gNumPointLights", NumLights);
            for (unsigned int i = 0; i < NumLights; i++)
            {
                char Name[128];
                memset(Name, 0, sizeof(Name));

                sprintf_s(Name, sizeof(Name), "gPointLights[%d].Base.Color", i);
                _shaderProgram.SetUniform(Name, pointLights[i].color);

                sprintf_s(Name, sizeof(Name), "gPointLights[%d].Base.AmbientIntensity", i);
                _shaderProgram.SetUniform(Name, pointLights[i].ambientIntensity);

                sprintf_s(Name, sizeof(Name), "gPointLights[%d].Base.DiffuseIntensity", i);
                _shaderProgram.SetUniform(Name, pointLights[i].diffuseIntensity);

                const glm::vec3& LocalPos = pointLights[i].GetLocalPosition();
                sprintf_s(Name, sizeof(Name), "gPointLights[%d].LocalPos", i);
                _shaderProgram.SetUniform(Name, LocalPos);

                sprintf_s(Name, sizeof(Name), "gPointLights[%d].Atten.Constant", i);
                _shaderProgram.SetUniform(Name, pointLights[i].attenuation.constant);

                sprintf_s(Name, sizeof(Name), "gPointLights[%d].Atten.Linear", i);
                _shaderProgram.SetUniform(Name, pointLights[i].attenuation.linear);

                sprintf_s(Name, sizeof(Name), "gPointLights[%d].Atten.Exp", i);
                _shaderProgram.SetUniform(Name, pointLights[i].attenuation.exp);;
            }

            auto numSpots = 2;
            _shaderProgram.SetUniform("gNumSpotLights", numSpots);
            for (unsigned int i = 0; i < numSpots; i++) {
                char Name[128];
                memset(Name, 0, sizeof(Name));

                sprintf_s(Name, sizeof(Name), "gSpotLights[%d].Base.Base.Color", i);
                _shaderProgram.SetUniform(Name, spotLights[i].color);

                sprintf_s(Name, sizeof(Name), "gSpotLights[%d].Base.Base.AmbientIntensity", i);
                _shaderProgram.SetUniform(Name, spotLights[i].ambientIntensity);

                sprintf_s(Name, sizeof(Name), "gSpotLights[%d].Base.Base.DiffuseIntensity", i);
                _shaderProgram.SetUniform(Name, spotLights[i].diffuseIntensity);

                sprintf_s(Name, sizeof(Name), "gSpotLights[%d].Base.LocalPos", i);
                _shaderProgram.SetUniform(Name, spotLights[i].GetLocalPosition());

                glm::vec3 Direction = spotLights[i].GetLocalDirection();
                Direction = glm::normalize(Direction);
                sprintf_s(Name, sizeof(Name), "gSpotLights[%d].Direction", i);
                _shaderProgram.SetUniform(Name, Direction);

                sprintf_s(Name, sizeof(Name), "gSpotLights[%d].Cutoff", i);
                const float cutoff = std::cos(glm::radians(spotLights[i].cutoff));
                _shaderProgram.SetUniform(Name, cutoff);

                sprintf_s(Name, sizeof(Name), "gSpotLights[%d].Base.Atten.Constant", i);
                _shaderProgram.SetUniform(Name, spotLights[i].attenuation.constant);

                sprintf_s(Name, sizeof(Name), "gSpotLights[%d].Base.Atten.Linear", i);
                _shaderProgram.SetUniform(Name, spotLights[i].attenuation.linear);

                sprintf_s(Name, sizeof(Name), "gSpotLights[%d].Base.Atten.Exp", i);
                _shaderProgram.SetUniform(Name, spotLights[i].attenuation.exp);
            }

            mesh.Render();
        }

        void onRender() override
        {
            Render::OpenGL::Commands::Viewport(0, 0, width(), height());
            Render::OpenGL::Commands::Clear(Render::ClearFlags::Color | Render::ClearFlags::Depth);

            _modelSampler.Bind(0);
            _shaderProgram.Bind();

            {
                renderMesh(_mesh, { -0.2f, 0.0f, 0.0f }, { 0.0f, AngleInRadians, 0.0f }, 0.5f);
                renderMesh(_mesh2, { 0.3f, 0.0f, 0.0f }, {}, 0.005f);
                renderMesh(_mesh3, { 0.0f, -0.5f, 0.0f }, {}, 1.0f);
                //renderMesh(_mesh4, { 0.0f, -0.5f, 0.0f }, {}, 0.5f);
                renderMesh(_mesh5, { 0.0f, -0.5f, 0.0f }, {}, 0.5f);
                renderMesh(_lightMesh, pointLights[0].worldPosition, {}, 0.5f);
                renderMesh(_lightMesh, pointLights[1].worldPosition, {}, 0.5f);
            }
        }

        void onKeyHandle(int key, int code, int action, int mode) override
        {
            if (action == GLFW_PRESS)
            {
                switch (key)
                {
                case GLFW_KEY_1:
                    pointLights[0].attenuation.linear += ATTEN_STEP;
                    pointLights[1].attenuation.linear += ATTEN_STEP;
                    break;

                case GLFW_KEY_2:
                    pointLights[0].attenuation.linear -= ATTEN_STEP;
                    pointLights[1].attenuation.linear -= ATTEN_STEP;
                    break;

                case GLFW_KEY_3:
                    pointLights[0].attenuation.exp += ATTEN_STEP;
                    pointLights[1].attenuation.exp += ATTEN_STEP;
                    break;

                case GLFW_KEY_4:
                    pointLights[0].attenuation.exp -= ATTEN_STEP;
                    pointLights[1].attenuation.exp -= ATTEN_STEP;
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

    private:
        void createGeometry()
        {
            _mesh.LoadMesh("models/ceramic_vase/antique_ceramic_vase.obj");
            _mesh2.LoadMesh("models/spider/spider.obj");
            _mesh3.LoadMesh("models/box_terrain/box_terrain.obj");
            //_mesh4.LoadMesh("models/vintage_grandfather_clock/vintage_grandfather_clock.obj");
            _mesh5.LoadMesh("models/vintage_wooden_drawer/vintage_wooden_drawer.obj");
            _lightMesh.LoadMesh("models/barrel/wine_barrel_01_4k.obj");
        }

        void createShaderProgram()
        {
            //_shaderProgram = MakeProgramFromFiles("Shaders/phong-lighting0-ambient.vert", "Shaders/phong-lighting0-ambient.frag");
            //_shaderProgram = MakeProgramFromFiles("Shaders/phong-lighting1-diffuse.vert", "Shaders/phong-lighting1-diffuse.frag");
            //_shaderProgram = MakeProgramFromFiles("Shaders/phong-lighting2-specular.vert", "Shaders/phong-lighting2-specular.frag");
            //_shaderProgram = MakeProgramFromFiles("Shaders/phong-lighting3-point-lights.vert", "Shaders/phong-lighting3-point-lights.frag");
            _shaderProgram = MakeProgramFromFiles("Shaders/phong-lighting4-spot-lights.vert", "Shaders/phong-lighting4-spot-lights.frag");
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
        Render::OpenGL::ShaderProgram _modelShaderProgram;

        Render::OpenGL::Sampler _modelSampler;

        float Scale = 0.5f;
        float AngleInRadians = 0.0f;
        float Loc = 0.0f;
        float DeltaSign = 1.0f;

        Assets::ImageLoader _imageLoader{};

        glm::mat4 projection{ 1.0f };
        // цель view-преобразования - переместить все объекты в world вместе с камерой так,
        // чтобы камера находилась в начале координат и смотрела вдоль положительной оси Z.
        // камера также должна быть параллельна земле.
        //glm::mat4 view{ 1.0f };
        Camera3 _camera;
        CameraController _cameraController;
        //FreeLookCameraController _cameraController;

        DirectionalLight dirLight;
        PointLight pointLights[OGLDEV_MAX_POINT_LIGHTS];
        SpotLight spotLights[OGLDEV_MAX_SPOT_LIGHTS];

        BasicMesh _mesh;
        BasicMesh _mesh2;
        BasicMesh _mesh3;
        BasicMesh _mesh4;
        BasicMesh _mesh5;

        BasicMesh _lightMesh;

        float _time = 0.0f;
    };
}
