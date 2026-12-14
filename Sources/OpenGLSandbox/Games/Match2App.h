#pragma once

#include <btBulletCollisionCommon.h>
#include "SandboxCommon/Games/Match2.h"
#include "SandboxCommon/Games/RandomSeed.h"

// Sandbox headers
#include "App/SandboxApp.h"
#include "Assets/AssimpModelLoader.h"
#include "Core/Math/Math.h"
#include "Render/Attribute.h"
#include "Render/SharedData.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/VertexArray.h"

namespace Eugenix
{
    class Match2App final : public SandboxApp
    {
      public:
        Match2App() : SandboxApp(1920, 980) {}

      protected:
        bool onInit() override
        {
            const auto card_scene = _modelLoader.Load("Models/card.obj");
            if (!card_scene)
                return false;
            Assets::AppendMesh(*card_scene->mMeshes[0], card_vertices, card_elements,
                               [](const Assets::MeshVertex& v) { return v.position; });

            _cardVbo.Create();
            _cardVbo.Storage(Core::MakeData(card_vertices));

            _cardEbo.Create();
            _cardEbo.Storage(Core::MakeData(card_elements));

            constexpr Render::Attribute position_attribute{0, 3, Render::DataType::Float, false, 0};

            _cardVao.Create();
            _cardVao.AttachVertices(0, _cardVbo, sizeof(glm::vec3));
            _cardVao.AttachIndices(_cardEbo);
            _cardVao.Attribute(position_attribute);

            _program = Eugenix::MakeProgramFromFiles("Shaders/simple_pos_transform_ubo.vert",
                                                     "Shaders/simple_pos_transform_ubo.frag");

            _cameraData.view = glm::mat4(1.0f);
            _cameraData.proj = glm::ortho(0.0f, static_cast<float>(width()), 0.0f,
                                          static_cast<float>(height()), -1.0f, 1.0f);

            _transformUbo.Create();
            _transformUbo.Storage(Core::MakeData(&_model), GL_DYNAMIC_STORAGE_BIT);
            _transformUbo.Bind(Render::BufferTarget::UBO, Render::BufferBinding::Transform);

            _cameraUbo.Create();
            _cameraUbo.Storage(Core::MakeData(&_cameraData), GL_DYNAMIC_STORAGE_BIT);
            _cameraUbo.Bind(Render::BufferTarget::UBO, Render::BufferBinding::Camera);

            _materialUbo.Create();
            _materialUbo.Storage(Core::MakeData(&_materialAlbedo), GL_DYNAMIC_STORAGE_BIT);
            _materialUbo.Bind(Render::BufferTarget::UBO, Render::BufferBinding::Material);

            std::mt19937 random(Sandbox::Games::RandomSeed());
            _game.Deal(random);

            _configuration = std::make_unique<btDefaultCollisionConfiguration>();
            _dispatcher = std::make_unique<btCollisionDispatcher>(_configuration.get());
            _broadphase = std::make_unique<btDbvtBroadphase>();
            _world = std::make_unique<btCollisionWorld>(_dispatcher.get(), _broadphase.get(),
                                                        _configuration.get());
            _cardShape = std::make_unique<btBoxShape>(btVector3(65.0f, 97.0f, 0.2f));

            for (int i = 0; i < Game::count; ++i)
            {
                auto object = std::make_unique<btCollisionObject>();
                object->setCollisionShape(_cardShape.get());
                object->setUserIndex(i);
                placeCard(*object);
                _world->addCollisionObject(object.get());
                _collisionObjects.push_back(std::move(object));
            }

            Render::OpenGL::Commands::Clear(0.08627450980392157f, 0.3803921568627451f, 0.05490196f);

            return true;
        }

        void onResize() override
        {
            if (width() <= 0 || height() <= 0)
                return;
            _cameraData.proj = glm::ortho(0.0f, float(width()), 0.0f, float(height()), -1.0f, 1.0f);
            if (_cameraUbo.NativeHandle())
                _cameraUbo.Update(Core::MakeData(&_cameraData));
            for (auto& object : _collisionObjects)
            {
                placeCard(*object);
                if (_world)
                    _world->updateSingleAabb(object.get());
            }
        }

        void onUpdate(float deltaTime) override
        {
            _game.Update(deltaTime);
        }

        void onRender() override
        {
            Render::OpenGL::Commands::Clear(Render::ClearFlags::Color | Render::ClearFlags::Depth);
            _program.Bind();
            _cardVao.Bind();

            for (int i = 0; i < Game::count; ++i)
            {
                const auto& card = _game.Cards()[i];
                if (card.removed)
                    continue;

                const auto color = _game.Color(card);
                _model = glm::translate(glm::mat4(1.0f), glm::vec3(cardPosition(i), 0.0f));
                _model = glm::scale(_model, glm::vec3(Game::cardScale, Game::cardScale, 1.0f));
                _model = glm::rotate(_model, card.Angle(), glm::vec3(0, 1, 0));

                _materialUbo.Update(Core::MakeData(&color));
                _transformUbo.Update(Core::MakeData(&_model));
                Render::OpenGL::Commands::DrawIndexed(Render::PrimitiveType::Triangles,
                    static_cast<uint32_t>(card_elements.size()), Render::DataType::UInt);
            }
        }

        void onKeyHandle(int key, int code, int action, int mode) override
        {
            if (key == GLFW_KEY_SPACE && action == GLFW_PRESS)
                _game.Restart();
        }
        void onMouseHandle(double xPos, double yPos) override
        {
            int windowWidth = 0, windowHeight = 0;
            glfwGetWindowSize(WindowHandle(), &windowWidth, &windowHeight);
            cursor_x = static_cast<float>(windowWidth > 0 ? xPos * width() / windowWidth : xPos);
            cursor_y = static_cast<float>(windowHeight > 0 ? yPos * height() / windowHeight : yPos);
        }

        void onMouseButtonHandle(int button, int action, int mods) override
        {
            if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS)
            {
                const glm::vec4 viewport{0.0f, 0.0f, (float)width(), (float)height()};

                auto start = glm::unProject(glm::vec3(cursor_x, height() - cursor_y, -1.0f), _cameraData.view,
                                            _cameraData.proj, viewport);
                auto end = glm::unProject(glm::vec3(cursor_x, height() - cursor_y, 1.0f), _cameraData.view,
                                          _cameraData.proj, viewport);
                end = start + glm::normalize(end - start) * 1000.0f;

                const btVector3 from(start.x, start.y, start.z);
                const btVector3 to(end.x, end.y, end.z);

                btCollisionWorld::ClosestRayResultCallback result(from, to);
                _world->rayTest(from, to, result);

                if (result.hasHit())
                    _game.Pick(result.m_collisionObject->getUserIndex());
            }
        }

        void onCleanup() override
        {
            if (_world)
                for (auto& object : _collisionObjects)
                    _world->removeCollisionObject(object.get());
            _collisionObjects.clear();
            _world.reset();
            _cardShape.reset();
            _broadphase.reset();
            _dispatcher.reset();
            _configuration.reset();
            _cardVao.Destroy();
            _cardVbo.Destroy();
            _cardEbo.Destroy();
            _transformUbo.Destroy();
            _cameraUbo.Destroy();
            _materialUbo.Destroy();
            _program.Destroy();
        }

      private:
        std::unique_ptr<btDefaultCollisionConfiguration> _configuration;
        std::unique_ptr<btCollisionDispatcher> _dispatcher;
        std::unique_ptr<btDbvtBroadphase> _broadphase;
        std::unique_ptr<btCollisionWorld> _world;
        std::unique_ptr<btBoxShape> _cardShape;
        std::vector<std::unique_ptr<btCollisionObject>> _collisionObjects;
        Assets::AssimpModelLoader _modelLoader{};

        Render::OpenGL::Buffer _cardVbo;
        Render::OpenGL::Buffer _cardEbo;
        Render::OpenGL::VertexArray _cardVao;

        Render::OpenGL::ShaderProgram _program;

        glm::mat4 _model{1.0f};
        glm::vec3 _materialAlbedo{1.0f, 0.0f, 0.0f};

        // UBOs
        Render::OpenGL::Buffer _transformUbo;
        Render::OpenGL::Buffer _cameraUbo;
        Render::OpenGL::Buffer _materialUbo;

        Eugenix::Render::Data::Camera _cameraData;

        std::vector<glm::vec3> card_vertices;
        std::vector<uint32_t> card_elements;

        float cursor_x = static_cast<float>(0.0f);
        float cursor_y = static_cast<float>(0.0f);

        using Game = Sandbox::Games::Match2;
        Game _game;

        glm::vec2 cardPosition(int index)
        {
            return glm::vec2(width(), height()) * 0.5f + Game::Center(index);
        }

        void placeCard(btCollisionObject& object)
        {
            const auto position = cardPosition(object.getUserIndex());
            btTransform transform;
            transform.setIdentity();
            transform.setOrigin(btVector3(position.x, position.y, 0.0f));
            object.setWorldTransform(transform);
        }
    };
} // namespace Eugenix
