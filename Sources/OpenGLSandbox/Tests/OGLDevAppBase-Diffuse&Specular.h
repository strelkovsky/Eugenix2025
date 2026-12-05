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
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/Texture2D.h"
#include "Render/OpenGL/VertexArray.h"

namespace Eugenix
{
    class OGLDevAppBaseBackup1 final : public SandboxApp
    {
    public:
        OGLDevAppBaseBackup1() : SandboxApp(1920, 1080) {}

    protected:
        bool onInit() override
        {
            createGeometry();
            createShaderProgram();
            createTextures();
            createSamplers();

            Render::OpenGL::Commands::Clear(0.0f, 0.0f, 0.0f);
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

            return true;
        }

        void onUpdate(float deltaTime) override
        {
            AngleInRadians += deltaTime * DeltaSign;
            if ((Loc >= 0.5f) || (Loc <= -0.4f))
                DeltaSign *= -1;

            cubeWorldTransform.SetPosition(0.0f, 0.0f, 0.0f);
            cubeWorldTransform.SetRotation(0.0, AngleInRadians, 0.0);
            cubeWorldTransform.SetScale(Scale);

            WorldTransform& worldTransform = _mesh.GetWorldTransform();
            worldTransform.SetRotation(0.0f, AngleInRadians, 0.0f);

            PersProjInfo perspInfo = { 45.0f, width(), height(), 0.1f, 100.0f };
            projection = Perspective(perspInfo);

            _cameraController.ProcessKeyboard(WindowHandle(), _camera, deltaTime);
        }

        void onRender() override
        {
            Render::OpenGL::Commands::Viewport(0, 0, width(), height());
            Render::OpenGL::Commands::Clear(Render::ClearFlags::Color | Render::ClearFlags::Depth);

            _shaderProgram.Bind();
            {
                _modelSampler.Bind(0);

                WorldTransform& worldTransform = _mesh.GetWorldTransform();

                worldTransform.SetScale(0.5f);
                worldTransform.SetPosition(-0.2f, 0.0f, 0.0f);
                worldTransform.Rotate(0.0f, 0.0f, 0.0f);

                glm::mat4 World = worldTransform.GetMatrix();

                dirLight.CalcLocalDirection(World);

                auto finalMatrix = projection * _camera.GetViewMatrix() * World;
                _shaderProgram.SetUniform("gWorld", finalMatrix);
                _shaderProgram.SetUniform("gDirectionalLight.Color", dirLight.color);
                _shaderProgram.SetUniform("gDirectionalLight.Color", dirLight.color);
                _shaderProgram.SetUniform("gDirectionalLight.AmbientIntensity", dirLight.ambientIntensity);
                _shaderProgram.SetUniform("gDirectionalLight.DiffuseIntensity", dirLight.diffuseIntensity);
                _shaderProgram.SetUniform("gDirectionalLight.Direction", dirLight.GetLocalDirection());
                _shaderProgram.SetUniform("gMaterial.AmbientColor", _mesh.GetMaterial().ambientColor);
                _shaderProgram.SetUniform("gMaterial.DiffuseColor", _mesh.GetMaterial().diffuseColor);
                _shaderProgram.SetUniform("gMaterial.SpecularColor", _mesh.GetMaterial().specularColor);

                // преобразование камеры из мирового пространства в локальное.
                glm::mat4 CameraToLocalTranslation = worldTransform.GetReversedTranslationMatrix();
                glm::mat4 CameraToLocalRotation = worldTransform.GetReversedRotationMatrix();
                glm::mat4 CameraToLocalTransformation = CameraToLocalRotation * CameraToLocalTranslation;
                glm::vec4 CameraWorldPos = glm::vec4(_camera.GetPosition(), 1.0f);
                glm::vec4 CameraLocalPos = CameraToLocalTransformation * CameraWorldPos;
                glm::vec3 CameraLocalPos3f(CameraLocalPos);
                _shaderProgram.SetUniform("Test", CameraLocalPos3f);
                _shaderProgram.SetUniform("gCameraLocalPos", CameraLocalPos3f);

                _mesh.Render();
            }
            {
                _modelSampler.Bind(0);

                WorldTransform& worldTransform = _mesh2.GetWorldTransform();

                worldTransform.SetScale(0.005f);
                worldTransform.SetPosition(0.3f, 0.0f, 0.0f);
                worldTransform.Rotate(0.0f, 0.0f, 0.0f);

                glm::mat4 World = worldTransform.GetMatrix();

                dirLight.CalcLocalDirection(World);

                auto finalMatrix = projection * _camera.GetViewMatrix() * World;
                _shaderProgram.SetUniform("gWorld", finalMatrix);
                _shaderProgram.SetUniform("gDirectionalLight.Color", dirLight.color);
                _shaderProgram.SetUniform("gDirectionalLight.Color", dirLight.color);
                _shaderProgram.SetUniform("gDirectionalLight.AmbientIntensity", dirLight.ambientIntensity);
                _shaderProgram.SetUniform("gDirectionalLight.DiffuseIntensity", dirLight.diffuseIntensity);
                _shaderProgram.SetUniform("gDirectionalLight.Direction", dirLight.GetLocalDirection());
                _shaderProgram.SetUniform("gMaterial.AmbientColor", _mesh.GetMaterial().ambientColor);
                _shaderProgram.SetUniform("gMaterial.DiffuseColor", _mesh.GetMaterial().diffuseColor);
                _shaderProgram.SetUniform("gMaterial.SpecularColor", _mesh.GetMaterial().specularColor);

                // преобразование камеры из мирового пространства в локальное.
                glm::mat4 CameraToLocalTranslation = worldTransform.GetReversedTranslationMatrix();
                glm::mat4 CameraToLocalRotation = worldTransform.GetReversedRotationMatrix();
                glm::mat4 CameraToLocalTransformation = CameraToLocalRotation * CameraToLocalTranslation;
                glm::vec4 CameraWorldPos = glm::vec4(_camera.GetPosition(), 1.0f);
                glm::vec4 CameraLocalPos = CameraToLocalTransformation * CameraWorldPos;
                glm::vec3 CameraLocalPos3f(CameraLocalPos);
                _shaderProgram.SetUniform("gCameraLocalPos", CameraLocalPos3f);

                _mesh2.Render();
            }
        }

        void onKeyHandle(int key, int code, int action, int mode) override
        {
            if (action == GLFW_PRESS)
            {
                // _camera.ProceedKey(key);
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
            //_mesh.LoadMesh("models/barrel/wine_barrel_01_4k.obj");
            _mesh.LoadMesh("models/ceramic_vase/antique_ceramic_vase.obj");
            _mesh2.LoadMesh("models/spider/spider.obj");
        }

        void createShaderProgram()
        {
            //_shaderProgram = MakeProgramFromFiles("Shaders/phong-lighting0-ambient.vert", "Shaders/phong-lighting0-ambient.frag");
            //_shaderProgram = MakeProgramFromFiles("Shaders/phong-lighting1-diffuse.vert", "Shaders/phong-lighting1-diffuse.frag");
            _shaderProgram = MakeProgramFromFiles("Shaders/phong-lighting2-specular.vert", "Shaders/phong-lighting2-specular.frag");
        }

        void createTextures()
        {
        }

        void createSamplers()
        {
            _modelSampler.Create();
            _modelSampler.Parameter(Render::TextureParam::MinFilter, Render::TextureFilter::Linear);
            _modelSampler.Parameter(Render::TextureParam::MagFilter, Render::TextureFilter::Linear);
            _modelSampler.Parameter(Render::TextureParam::WrapS, Render::TextureWrapping::ClampToEdge);
            _modelSampler.Parameter(Render::TextureParam::WrapT, Render::TextureWrapping::ClampToEdge);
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

        WorldTransform cubeWorldTransform;

        DirectionalLight dirLight;

        BasicMesh _mesh;
        BasicMesh _mesh2;
    };
}
