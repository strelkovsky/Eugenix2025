#pragma once

#include "LearnOpenGLApp-Base.h"
#include "SandboxCommon/Scenes/ColorBlending.h"

namespace Eugenix
{
    class LearnOpenGLColorBlendingApp final : public LearnOpenGLAppBase
    {
    protected:
        bool onInit() override
        {
            if (!LearnOpenGLAppBase::onInit())
                return false;

            // Unit quad centered at the origin, matching the Vulkan plane.
            const std::array<Render::Vertex::PosNormalUV, 6> paneVertices = {{
                {{-1,  1, 0}, {0, 0, 1}, {0, 0}},
                {{-1, -1, 0}, {0, 0, 1}, {0, 1}},
                {{ 1, -1, 0}, {0, 0, 1}, {1, 1}},
                {{-1,  1, 0}, {0, 0, 1}, {0, 0}},
                {{ 1, -1, 0}, {0, 0, 1}, {1, 1}},
                {{ 1,  1, 0}, {0, 0, 1}, {1, 0}}
            }};

            Render::OpenGL::Buffer paneVbo;
            paneVbo.Create();
            paneVbo.Storage(Core::MakeData(&paneVertices));

            _paneVao.Create();
            _paneVao.AttachVertices(0, paneVbo, sizeof(Render::Vertex::PosNormalUV));
            _paneVao.Attribute(position_attribute);
            _paneVao.Attribute(normal_attribute);
            _paneVao.Attribute(uv_attribute);

            const auto img = _imageLoader.Load("Textures/blending_transparent_window.png");
            _transparentTexture.Create();
            _transparentTexture.Upload(img);

            _alphaSampler.Create();
            _alphaSampler.Parameter(Render::TextureParam::WrapS, Render::TextureWrapping::ClampToEdge);
            _alphaSampler.Parameter(Render::TextureParam::WrapT, Render::TextureWrapping::ClampToEdge);
            _alphaSampler.Parameter(Render::TextureParam::MinFilter, Render::TextureFilter::Linear);
            _alphaSampler.Parameter(Render::TextureParam::MagFilter, Render::TextureFilter::Linear);

            Render::OpenGL::Commands::Clear(0.1f, 0.1f, 0.1f);

            Render::OpenGL::Pipeline::Enable(Render::PipelineFeature::DepthTest);
            Render::OpenGL::Pipeline::Blend(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, _lockCursor ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);

            _model = _modelLoader.Load("Models/nanosuit/nanosuit.obj");

            return true;
        }

        void onUpdate(float deltaTime) override
        {
            proceedCamera(deltaTime);
            proceedLights(deltaTime);
        }

        void onDebugUI() override
        {
            editLights();
        }

        void sceneControls() override
        {
            ImGui::Checkbox("Sort transparent panes", &_sortPanes);
        }

        void onRender() override
        {
            namespace Scene = Sandbox::Scenes::Blending;
            using namespace Render;

            const auto view = _camera.View();
            const auto projection = glm::perspective(glm::radians(45.0f), float(width()) / height(), 0.1f, 100.0f);
            Scene::BuildQueue(_queue, _camera.Position(), static_cast<float>(glfwGetTime()), lights,
                              {projection * view, Math::Frustum::NearNO,
                               _queueStats.frustumCulling, &_queueDebug},
                              _model.Bounds());
            const auto order = _sortPanes ? TransparentOrder::BackToFront : TransparentOrder::Submission;

            OpenGL::Commands::Viewport(0, 0, width(), height());
            OpenGL::Commands::Clear(ClearFlags::Color | ClearFlags::Depth);
            OpenGL::Pipeline::Disable(PipelineFeature::Blend);

            prepareLighting(view, projection);
            // The first visible object can be the suit or floor when all containers are culled.
            _defaultSampler.Bind(0);

            const RenderItem* previous = nullptr;
            for (const auto batch : _queue.Batches(_queueStats, order))
            {
                const auto& first = batch.front();
                if (!previous || previous->pipeline != first.pipeline)
                {
                    if (first.pipeline == Scene::Unlit)
                    {
                        _lampShader.Bind(&_stateCache);
                        _lampShader.SetUniform("view", view);
                        _lampShader.SetUniform("projection", projection);
                    }
                    else if (first.pipeline == Scene::Alpha)
                    {
                        OpenGL::Pipeline::Enable(PipelineFeature::Blend);
                        OpenGL::Commands::DepthMask(false);
                        _defaultShader.Bind(&_stateCache);
                    }
                }
                if (!previous || previous->material != first.material)
                    bindMaterial(first.material);

                for (const auto& item : batch)
                {
                    if (item.pipeline == Scene::Unlit)
                    {
                        _lampShader.SetUniform("model", item.model);
                        _lampShader.SetUniform("lightColor", glm::vec3(item.color));
                    }
                    else
                        _defaultShader.SetUniform("model", item.model);

                    if (item.mesh == Scene::Nanosuit)
                        _model.Render(&_stateCache);
                    else
                        OpenGL::Commands::DrawVertices(PrimitiveType::Triangles,
                                                      item.mesh == Scene::Cube ? 36 : 6);
                }
                previous = &first;
            }

            OpenGL::Commands::DepthMask(true);
            OpenGL::Pipeline::Disable(PipelineFeature::Blend);
        }

    private:
        void bindMaterial(uint32_t material)
        {
            namespace Scene = Sandbox::Scenes::Blending;
            switch (material)
            {
            case Scene::Container:
                _cubeDiffuseTexture.Bind();
                _cubeSpecularTexture.Bind(1);
                _cubeVao.Bind(&_stateCache);
                break;
            case Scene::Suit:
                // Model::Render binds the material and VAO of each submesh.
                break;
            case Scene::Metal:
                _planeVao.Bind(&_stateCache);
                _metalAlbedo.Bind();
                glBindTextureUnit(1, 0);
                break;
            case Scene::Lamp:
                _lightSourceVao.Bind(&_stateCache);
                break;
            case Scene::Window:
                _alphaSampler.Bind(0);
                _paneVao.Bind(&_stateCache);
                _transparentTexture.Bind();
                glBindTextureUnit(1, 0);
                break;
            }
        }

        void prepareLighting(const glm::mat4& view, const glm::mat4& projection)
        {
            _defaultShader.Bind(&_stateCache);
            _defaultShader.SetUniform("view", view);
            _defaultShader.SetUniform("projection", projection);
            _defaultShader.SetUniform("viewPos", _camera.Position());
            _defaultShader.SetUniform("material.diffuse", 0);
            _defaultShader.SetUniform("material.specular", 1);
            _defaultShader.SetUniform("material.shininess", 32.0f);
            _defaultShader.SetUniform("material.alphaMode", 2);

            int pointLightIndex = 0;
            for (const auto& light : lights)
            {
                if (light.type == LightType::Directional)
                {
                    _defaultShader.SetUniform("dirLight.direction", light.direction);
                    _defaultShader.SetUniform("dirLight.ambient", light.ambient);
                    _defaultShader.SetUniform("dirLight.diffuse", light.diffuse);
                    _defaultShader.SetUniform("dirLight.specular", light.specular);
                }
                else if (light.type == LightType::Point)
                {
                    _defaultShader.SetUniform(std::format("pointLights[{}].position", pointLightIndex), light.position);
                    _defaultShader.SetUniform(std::format("pointLights[{}].ambient", pointLightIndex), light.ambient);
                    _defaultShader.SetUniform(std::format("pointLights[{}].diffuse", pointLightIndex), light.diffuse);
                    _defaultShader.SetUniform(std::format("pointLights[{}].specular", pointLightIndex), light.specular);
                    _defaultShader.SetUniform(std::format("pointLights[{}].constant", pointLightIndex), light.constant);
                    _defaultShader.SetUniform(std::format("pointLights[{}].linear", pointLightIndex), light.linear);
                    _defaultShader.SetUniform(std::format("pointLights[{}].quadratic", pointLightIndex), light.quadratic);
                    pointLightIndex++;
                }
                else if (light.type == LightType::Spot)
                {
                    _defaultShader.SetUniform("spotLight.position", light.position);
                    _defaultShader.SetUniform("spotLight.direction", light.direction);
                    _defaultShader.SetUniform("spotLight.ambient", light.ambient);
                    _defaultShader.SetUniform("spotLight.diffuse", light.diffuse);
                    _defaultShader.SetUniform("spotLight.specular", light.specular);
                    _defaultShader.SetUniform("spotLight.constant", light.constant);
                    _defaultShader.SetUniform("spotLight.linear", light.linear);
                    _defaultShader.SetUniform("spotLight.quadratic", light.quadratic);
                    _defaultShader.SetUniform("spotLight.cutOff", light.cutOff);
                    _defaultShader.SetUniform("spotLight.outerCutOff", light.outerCutOff);
                }
            }
        }

        Render::RenderQueue _queue;
        bool _sortPanes{true};
        Render::OpenGL::Texture2D _transparentTexture;
        Render::OpenGL::Sampler _alphaSampler;
        Render::OpenGL::VertexArray _paneVao;
        Render::Model _model;
    };
}
