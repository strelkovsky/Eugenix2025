#pragma once

#include <chrono>

#include "OGLDevAssimp.h"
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

using clock_type = std::chrono::steady_clock;

namespace Eugenix
{
    constexpr uint32_t OGLDEV_MAX_POINT_LIGHTS = 2;
    constexpr uint32_t OGLDEV_MAX_SPOT_LIGHTS = 2;

    constexpr float ATTEN_STEP = 0.01f;

    // TODO : пора сделать уже фрейморкнутую обвязку для FrameBuffer
    //struct Framebuffer
    //{
        //vector(??)<Textures> colorAttachments;
        //std::optional<Texture> depthAttachment;
    //};
    class PickingTexture
    {
    public:
        PickingTexture() {}

        ~PickingTexture()
        {
            if (m_fbo != 0) {
                glDeleteFramebuffers(1, &m_fbo);
            }

            if (m_pickingTexture != 0) {
                glDeleteTextures(1, &m_pickingTexture);
            }

            if (m_depthTexture != 0) {
                glDeleteTextures(1, &m_depthTexture);
            }
        }

        void Init(unsigned int WindowWidth, unsigned int WindowHeight)
        {
            // Create the FBO
            glGenFramebuffers(1, &m_fbo);
            // мы можем привязать буфер для чтения или записи.
            // а можем указать GL_FRAMEBUFFER, и для чтения, и для записи.
            glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);

            // Create the texture object for the primitive information buffer
            glGenTextures(1, &m_pickingTexture);
            glBindTexture(GL_TEXTURE_2D, m_pickingTexture);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB32UI, WindowWidth, WindowHeight, 0, GL_RGB_INTEGER, GL_UNSIGNED_INT, NULL);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_pickingTexture, 0);

            // Create the texture object for the depth buffer
            glGenTextures(1, &m_depthTexture);
            glBindTexture(GL_TEXTURE_2D, m_depthTexture);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT, WindowWidth, WindowHeight, 0, GL_DEPTH_COMPONENT, GL_FLOAT, NULL);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_depthTexture, 0);

            // Verify that the FBO is correct
            GLenum Status = glCheckFramebufferStatus(GL_FRAMEBUFFER);

            if (Status != GL_FRAMEBUFFER_COMPLETE) {
                printf("FB error, status: 0x%x\n", Status);
                exit(1);
            }

            // Restore the default framebuffer
            glBindTexture(GL_TEXTURE_2D, 0);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
        }

        void EnableWriting()
        {
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_fbo);
        }

        void DisableWriting()
        {
            // Bind back the default framebuffer
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        }

        struct PixelInfo
        {
            uint32_t ObjectID = 0;
            uint32_t DrawID = 0;
            uint32_t PrimID = 0;

            void Print()
            {
                printf("Object %d draw %d prim %d\n", ObjectID, DrawID, PrimID);
            }
        };

        PixelInfo ReadPixel(unsigned int x, unsigned int y)
        {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, m_fbo);

            glReadBuffer(GL_COLOR_ATTACHMENT0);

            PixelInfo Pixel{};
            glReadPixels(x, y, 1, 1, GL_RGB_INTEGER, GL_UNSIGNED_INT, &Pixel);

            glReadBuffer(GL_NONE);

            glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);

            return Pixel;
        }

    private:
        // можно представить фреймбуффер как тонкий мета-объект, который предоставляет доступ к текстуре.
        // фактическое хранилище находится внутри текстуры, а буфер кадров нам нужен, потому что мы можем рендерить
        // изображение сразу в несколько текстур.
        GLuint m_fbo = 0;
        // текстура
        GLuint m_pickingTexture = 0;
        // буфер глубины
        // объекты в трехмерном пространстве могут перекрывать друг друга, и в таких случаях мы хотим иметь возможность
        // выбрать объект, который находится ближе всего к камере.
        GLuint m_depthTexture = 0;
    };

    class OGLDevAppBase final : public SandboxApp
    {
    public:
        OGLDevAppBase() : SandboxApp(1920, 1080) {}

    protected:
        bool onInit() override
        {
            createGeometry();
            createShaderProgram();
            createSamplers();

            Render::OpenGL::Commands::Clear(0.3f, 0.3f, 0.3f);
            // когда у вас есть замкнутая поверхность, нужно включить отбраковку граней, чтобы включить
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

            m_worldPos[0] = glm::vec3(-1.0f, 0.0f, -2.5f);
            m_worldPos[1] = glm::vec3(1.0f, 0.0f, -2.5f);
            m_worldPos[2] = glm::vec3(0.0f, 2.0f, -5.0f);

            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);

            m_pickingTexture.Init(width(), height());

            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _time += deltaTime;

            AngleInRadians += deltaTime * DeltaSign;
            if ((Loc >= 0.5f) || (Loc <= -0.4f))
                DeltaSign *= -1;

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

        void pickingPhase()
        {
            m_pickingTexture.EnableWriting();

            //у тебя color attachment имеет формат: GL_RGB32UI
            //glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            //Это целочисленная текстура, а такие буферы нельзя нормально чистить через обычный glClear(GL_COLOR_BUFFER_BIT) с glClearColor. Для integer attachment надо использовать glClearBufferuiv.
            const GLuint clearColor[3] = { 0, 0, 0 };
            glClearBufferuiv(GL_COLOR, 0, clearColor);

            const float clearDepth = 1.0f;
            glClearBufferfv(GL_DEPTH, 0, &clearDepth);

            _pickingProgram.Bind();
            //m_pickingEffect.Enable();

            WorldTransform& worldTransform = _mesh.GetWorldTransform();
            glm::mat4 View = _camera.GetViewMatrix();

            for (uint32_t i = 0; i < (int)ARRAY_SIZE_IN_ELEMENTS(m_worldPos); i++)
            {
                worldTransform.SetPosition(m_worldPos[i]);
                // Background is zero, the real objects start at 1
                _pickingProgram.SetUniform("gObjectIndex", i + 1);
                glm::mat4 World = worldTransform.GetMatrix();
                glm::mat4 WVP = projection * View * World;
                _pickingProgram.SetUniform("gWVP", WVP);
                for (uint32_t draw = 0; draw < _mesh.NumSubMeshes(); draw++)
                {
                    _pickingProgram.SetUniform("gDrawIndex", draw);
                    _mesh.RenderSubMesh(draw);
                }
            }

            m_pickingTexture.DisableWriting();
        }

        void uploadDirectionalLight(const Eugenix::Render::OpenGL::ShaderProgram& shaderProgram, WorldTransform& worldTransform)
        {
            shaderProgram.SetUniform("gDirectionalLight.Base.Color", dirLight.color);
            shaderProgram.SetUniform("gDirectionalLight.Base.AmbientIntensity", dirLight.ambientIntensity);
            shaderProgram.SetUniform("gDirectionalLight.Base.DiffuseIntensity", dirLight.diffuseIntensity);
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
            constexpr int numLights = OGLDEV_MAX_POINT_LIGHTS;
            shaderProgram.SetUniform("gNumPointLights", numLights);

            for (unsigned int i = 0; i < numLights; i++)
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
            constexpr int numSpots = OGLDEV_MAX_SPOT_LIGHTS;
            shaderProgram.SetUniform("gNumSpotLights", numSpots);
            for (unsigned int i = 0; i < numSpots; i++)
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

            uploadDirectionalLight(_shaderProgram, worldTransform);
            uploadMaterial(mesh.GetMaterial(), _shaderProgram);
            uploadPointLights(_shaderProgram, worldTransform);
            uploadSpotLights(_shaderProgram, worldTransform);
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

        void uploadMaterial(SkinnedMesh& mesh)
        {
            _shaderProgram.SetUniform("gMaterial.AmbientColor", mesh.GetMaterial().ambientColor);
            _shaderProgram.SetUniform("gMaterial.DiffuseColor", mesh.GetMaterial().diffuseColor);
            _shaderProgram.SetUniform("gMaterial.SpecularColor", mesh.GetMaterial().specularColor);
            _shaderProgram.SetUniform("gMaterial.Shininess", 32.0f);
        }

        void onRender() override
        {
            Render::OpenGL::Commands::Viewport(0, 0, width(), height());
            Render::OpenGL::Commands::Clear(Render::ClearFlags::Color | Render::ClearFlags::Depth);

            // If the left mouse button is clicked check if it hit a triangle
            // and color it red
            if (m_leftMouseButton.isPressed)
            {
                pickingPhase();
                HandleMouseButtonPressed();
            }
            else
            {
                m_clicked_object_id = -1;
            }

            _modelSampler.Bind(0);

            _shaderProgram.Bind();
            for (unsigned int i = 0; i < ARRAY_SIZE_IN_ELEMENTS(m_worldPos); i++)
            {
                if (i == m_clicked_object_id)
                {
                    _shaderProgram.SetUniform("ColorMod", glm::vec4(0.0f, 1.0, 0.0, 1.0f));
                }
                else
                {
                    _shaderProgram.SetUniform("ColorMod", glm::vec4(1.0f, 1.0, 1.0, 1.0f));
                }

                renderMesh(_mesh, m_worldPos[i], { 0.0f, 0.0f, 0.0f }, 0.005f);
            }
        }

        void HandleMouseButtonPressed()
        {
            if (m_leftMouseButton.FirstTime)
            {
                PickingTexture::PixelInfo Pixel = m_pickingTexture.ReadPixel(m_leftMouseButton.x, height() - m_leftMouseButton.y - 1);

                if (Pixel.ObjectID != 0)
                {
                    glm::mat4 View = _camera.GetViewMatrix();

                    // Compensate for the SetObjectindex call in the picking phase
                    m_clicked_object_id = Pixel.ObjectID - 1;
                    assert(m_clicked_object_id < ARRAY_SIZE_IN_ELEMENTS(m_worldPos));
                    m_objViewSpacePos = View * glm::vec4(m_worldPos[m_clicked_object_id], 1.0f);
                    m_leftMouseButton.FirstTime = false;
                }
                return;
            }

            DragTheObject();
        }

        void DragTheObject()
        {
            glm::mat4 ProjectionInv = glm::inverse(projection);

            // Step 1 - Viewport to NDC
            float mouse_x = (float)m_leftMouseButton.x;
            float mouse_y = (float)m_leftMouseButton.y;

            float ndc_x = (2.0f * mouse_x) / width() - 1.0f;
            float ndc_y = 1.0f - (2.0f * mouse_y) / height(); // flip the Y axis

            // Step 2 - NDC to view (my version)
            float focal_length = 1.0f / tanf(glm::radians(45.0f / 2.0f));
            float ar = (float)width() / (float)height();
            glm::vec3 ray_view(-ndc_x / focal_length, -(ndc_y * ar) / focal_length, 1.0f);

            // Step 2 - NDC to view (Anton's version)
            glm::vec4 ray_ndc_4d(ndc_x, ndc_y, 1.0f, 1.0f);
            glm::vec4 ray_view_4d = ProjectionInv * ray_ndc_4d;

            // Step 3 - intersect view vector with object Z plane (in view)
            glm::vec4 view_space_intersect = glm::vec4(ray_view * m_objViewSpacePos.z, 1.0f);

            // Step 4 - View to World space
            glm::mat4 View = _camera.GetViewMatrix();
            glm::mat4 InvView = glm::inverse(View);
            glm::vec4 point_world = InvView * view_space_intersect;
            m_worldPos[m_clicked_object_id] = glm::vec3(point_world);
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

                case GLFW_KEY_SPACE:
                    _disableCamera = !_disableCamera;
                    break;
                }
            }
        }

        void onMouseHandle(double xPos, double yPos) override
        {
            //_camera.ProceedMouse(xPos, yPos);
            // TODO : перенести в Update(?) после того, как будет выделен модуль Platform с инпутом.
            if (!_disableCamera)
                _cameraController.ProcessMouse(_camera, xPos, yPos);

            if (m_leftMouseButton.isPressed) {
                m_leftMouseButton.x = xPos;
                m_leftMouseButton.y = yPos;
            }
        }

        void onMouseButtonHandle(int button, int action, int mods) override
        {
            if (button == GLFW_MOUSE_BUTTON_LEFT)
            {
                m_leftMouseButton.isPressed = (action == GLFW_PRESS);
                if (!m_leftMouseButton.isPressed)
                {
                    m_leftMouseButton.FirstTime = true;
                }

                double x, y;
                glfwGetCursorPos(WindowHandle(), &x, &y);

                m_leftMouseButton.x = x;
                m_leftMouseButton.y = y;
            }
        }

    private:
        void createGeometry()
        {
            _mesh.LoadMesh("models/spider/spider.obj");
        }

        void createShaderProgram()
        {
            _shaderProgram = MakeProgramFromFiles("Shaders/phong-lighting4-spot-lights-world-space.vert", "Shaders/phong-lighting4-spot-lights-world-space-colormod.frag");
            _pickingProgram = MakeProgramFromFiles("Shaders/picking.vert", "Shaders/picking.frag");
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
        Render::OpenGL::ShaderProgram _pickingProgram;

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

        float _time = 0.0f;

        PickingTexture m_pickingTexture;
        struct
        {
            bool isPressed = false;
            bool FirstTime = true;
            int x;
            int y;
        } m_leftMouseButton;

        glm::vec3 m_worldPos[3];
        glm::vec4 m_objViewSpacePos;

        int m_clicked_object_id = -1;

        bool _disableCamera = false;
    };
}
