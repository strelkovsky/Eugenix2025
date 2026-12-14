#pragma once

#include <cstdint>

#include <btBulletCollisionCommon.h>

#include "Shared.h"
#include "SandboxCommon/Games/TicTacToe.h"

// Engine headers
#include "Engine/IO/IO.h"

// Sandbox headers
#include "App/SandboxApp.h"
#include "Assets/AssimpModelLoader.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/VertexArray.h"
#include "Render/Attribute.h"
#include "Render/Mesh.h"
#include "Render/SharedData.h"
#include "Render/Utils/MeshGenerator.h"

#include "../Tests/TestUtils.h"

class PhysicsDebugRenderer final : public btIDebugDraw
{
public:
    struct Settings
    {
        size_t initialCapacityBytes = 256 * 1024;
        int debugMode = btIDebugDraw::DBG_DrawWireframe | btIDebugDraw::DBG_DrawAabb;
    };

    PhysicsDebugRenderer() = default;
    explicit PhysicsDebugRenderer(const Settings& s) { Init(s); }

    void Init(const Settings& settings)
    {
        _settings = settings;
        _debugMode = settings.debugMode;

        _capacityBytes = std::max<size_t>(1, settings.initialCapacityBytes);

        _vbo.Create();
        _vbo.Storage(Eugenix::Core::Data{ nullptr, _capacityBytes }, GL_DYNAMIC_STORAGE_BIT);

        constexpr Eugenix::Render::Attribute position_attr{ 0, 3, Eugenix::Render::DataType::Float, GL_FALSE, 0 };

        _vao.Create();
        _vao.AttachVertices(0, _vbo, sizeof(float) * 3);
        _vao.Attribute(position_attr);
    }

    void Shutdown()
    {
        _vao.Destroy();
        _vbo.Destroy();
        _vertices.clear();
        _vertices.shrink_to_fit();
        _capacityBytes = 0;
    }

    void Attach(btCollisionWorld& world)
    {
        _world = &world;
        world.setDebugDrawer(this);
        setDebugMode(_debugMode);
    }

    void Render()
    {
        clearLines();

        _world->debugDrawWorld();

        if (_vertices.empty())
            return;

        const size_t neededBytes = _vertices.size() * sizeof(float);
        ensureCapacity(neededBytes);

        _vbo.Update(Eugenix::Core::MakeData(_vertices));
        _vao.Bind();

        Eugenix::Render::OpenGL::Commands::DrawVertices(
            Eugenix::Render::PrimitiveType::Lines,
            static_cast<uint32_t>(_vertices.size() / 3)
        );
    }

    //
    // Bullet overrides
    //

    void drawLine(const btVector3& from, const btVector3& to, const btVector3& color) override
    {
        _vertices.push_back(from.x());
        _vertices.push_back(from.y());
        _vertices.push_back(from.z());

        _vertices.push_back(to.x());
        _vertices.push_back(to.y());
        _vertices.push_back(to.z());
    }

    void clearLines() override
    {
        _vertices.clear();
    }

    void drawContactPoint(const btVector3& PointOnB, const btVector3& normalOnB, btScalar distance, int lifeTime, const btVector3& color) override {}
    void reportErrorWarning(const char* warningString) override {}
    void draw3dText(const btVector3& location, const char* textString) override {}

    void setDebugMode(int debugMode) override { _debugMode = debugMode; }
    int getDebugMode() const override { return _debugMode; }

//private:

private:
    void ensureCapacity(size_t neededBytes)
    {
        if (neededBytes == 0)
            return;

        if (_capacityBytes == 0)
            _capacityBytes = std::max<size_t>(1, _settings.initialCapacityBytes);

        if (neededBytes <= _capacityBytes)
            return;

        while (neededBytes > _capacityBytes)
            _capacityBytes *= 2;

        _vbo.Destroy();
        _vbo.Create();
        _vbo.Storage(Eugenix::Core::Data{ nullptr, _capacityBytes }, GL_DYNAMIC_STORAGE_BIT);

        constexpr Eugenix::Render::Attribute position_attr{ 0, 3, Eugenix::Render::DataType::Float, GL_FALSE, 0 };

        _vao.Destroy();
        _vao.Create();
        _vao.AttachVertices(0, _vbo, sizeof(float) * 3);
        _vao.Attribute(position_attr);
    }

    btCollisionWorld* _world{ nullptr };

    Settings _settings{};
    int _debugMode = btIDebugDraw::DBG_DrawWireframe;

    std::vector<float> _vertices;

    Eugenix::Render::OpenGL::Buffer _vbo;
    Eugenix::Render::OpenGL::VertexArray _vao;

    size_t _capacityBytes{ 0 };
};

namespace Eugenix
{
    class TicTacToeApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _program = Eugenix::MakeProgramFromFiles("Shaders/simple_pos_transform_ubo.vert", "Shaders/simple_pos_transform_ubo.frag");

            constexpr Eugenix::Render::Attribute position_attribute{ 0, 3, Eugenix::Render::DataType::Float, GL_FALSE,  0 };

            const auto pieces = _modelLoader.Load("Models/tictactoe/grid_pieces.obj");
            if (!pieces || pieces->mNumMeshes < 2)
                return false;
            const auto o_mesh = pieces->mMeshes[1];
            const auto x_mesh = pieces->mMeshes[0];

            Assets::AppendMesh(*o_mesh, o_geometry.vertices, o_geometry.elements,
                [](const Assets::MeshVertex& v) { return v.position; });

            oVbo.Create();
            oVbo.Storage(Core::MakeData(o_geometry.vertices));

            oEbo.Create();
            oEbo.Storage(Core::MakeData(o_geometry.elements));

            _oVao.Create();
            _oVao.AttachVertices(0, oVbo, sizeof(glm::vec3));
            _oVao.AttachIndices(oEbo);
            _oVao.Attribute(position_attribute);

            Assets::AppendMesh(*x_mesh, x_geometry.vertices, x_geometry.elements,
                [](const Assets::MeshVertex& v) { return v.position; });

            xVbo.Create();
            xVbo.Storage(Core::MakeData(x_geometry.vertices));

            xEbo.Create();
            xEbo.Storage(Core::MakeData(x_geometry.elements));

            _xVao.Create();
            _xVao.AttachVertices(0, xVbo, sizeof(glm::vec3));
            _xVao.AttachIndices(xEbo);
            _xVao.Attribute(position_attribute);

            const auto grid_scene = _modelLoader.Load("Models/tictactoe/grid.obj");
            if (!grid_scene)
                return false;
            const auto grid_mesh = grid_scene->mMeshes[0];

            Assets::AppendMesh(*grid_mesh, grid_geometry.vertices, grid_geometry.elements,
                [](const Assets::MeshVertex& v) { return v.position; });

            gridVbo.Create();
            gridVbo.Storage(Core::MakeData(grid_geometry.vertices));

            gridEbo.Create();
            gridEbo.Storage(Core::MakeData(grid_geometry.elements));

            _gridVao.Create();
            _gridVao.AttachVertices(0, gridVbo, sizeof(glm::vec3));
            _gridVao.AttachIndices(gridEbo);
            _gridVao.Attribute(position_attribute);

            _cameraData.view = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -4.0f));
            _cameraData.proj =  glm::perspective(glm::radians(60.0f), static_cast<float>(width()) / static_cast<float>(height()), 0.1f, 100.0f);

            _transformUbo.Create();
            _transformUbo.Storage(Core::MakeData(&_model), GL_DYNAMIC_STORAGE_BIT);
            //glBindBufferBase(GL_UNIFORM_BUFFER, (GLint)UBO::Location::Transform, _transformUbo.NativeHandle());
            _transformUbo.Bind(Render::BufferTarget::UBO, Render::BufferBinding::Transform);

            _cameraUbo.Create();
            _cameraUbo.Storage(Core::MakeData(&_cameraData), GL_DYNAMIC_STORAGE_BIT);
            //glBindBufferBase(GL_UNIFORM_BUFFER, (GLint)UBO::Location::Camera, _cameraUbo.NativeHandle());
            _cameraUbo.Bind(Render::BufferTarget::UBO, Render::BufferBinding::Camera);

            _materialUbo.Create();
            _materialUbo.Storage(Core::MakeData(&_materialAlbedo), GL_DYNAMIC_STORAGE_BIT);
            //glBindBufferBase(GL_UNIFORM_BUFFER, (GLint)UBO::Location::Material, _materialUbo.NativeHandle());
            _materialUbo.Bind(Render::BufferTarget::UBO, Render::BufferBinding::Material);

            _configuration = std::make_unique<btDefaultCollisionConfiguration>();
            _dispatcher = std::make_unique<btCollisionDispatcher>(_configuration.get());
            _broadphase = std::make_unique<btDbvtBroadphase>();
            _world = std::make_unique<btCollisionWorld>(_dispatcher.get(), _broadphase.get(), _configuration.get());

            _physDebugRenderer = std::make_unique<PhysicsDebugRenderer>(
                PhysicsDebugRenderer::Settings{
                    .initialCapacityBytes = 256 * 1024,
                    .debugMode = btIDebugDraw::DBG_DrawWireframe | btIDebugDraw::DBG_DrawAabb
                }
            );
            _physDebugRenderer->setDebugMode(
                btIDebugDraw::DBG_DrawWireframe |
                btIDebugDraw::DBG_DrawAabb
            );
            _physDebugRenderer->Attach(*_world);

            _tileShape = std::make_unique<btBoxShape>(btVector3(0.5f, 0.5f, 0.105f));

            _state.Reset();
            for (int i = 0; i < Board::count; ++i)
            {
                const auto center = Board::Center(i);
                btTransform transform;
                transform.setIdentity();
                transform.setOrigin(btVector3(center.x, center.y, 0.0f));
                auto object = std::make_unique<btCollisionObject>();
                object->setCollisionShape(_tileShape.get());
                object->setWorldTransform(transform);
                object->setUserIndex(i);
                _world->addCollisionObject(object.get());
                _collisionObjects.push_back(std::move(object));
            }

            Render::OpenGL::Commands::Clear(0.42745098039215684f, 0.8823529411764706f, 0.8235294117647058f);

            return true;
        }

        void onCleanup() override
        {
            if (_world)
            {
                _world->setDebugDrawer(nullptr);
                for (auto& object : _collisionObjects) _world->removeCollisionObject(object.get());
            }
            _collisionObjects.clear();
            if (_physDebugRenderer) _physDebugRenderer->Shutdown();
            _physDebugRenderer.reset();
            _world.reset(); _tileShape.reset(); _broadphase.reset(); _dispatcher.reset(); _configuration.reset();
            _oVao.Destroy(); _xVao.Destroy(); _gridVao.Destroy();
            oVbo.Destroy(); oEbo.Destroy(); xVbo.Destroy(); xEbo.Destroy(); gridVbo.Destroy(); gridEbo.Destroy();
            _transformUbo.Destroy(); _cameraUbo.Destroy(); _materialUbo.Destroy(); _program.Destroy();
        }

        void onResize() override
        {
            if (width() <= 0 || height() <= 0) return;
            _cameraData.proj = glm::perspective(glm::radians(60.0f), float(width()) / float(height()), 0.1f, 100.0f);
            if (_cameraUbo.NativeHandle()) _cameraUbo.Update(Core::MakeData(&_cameraData));
        }

        virtual void onKeyHandle(int key, int code, int action, int mode) override
        {
            if (key == GLFW_KEY_SPACE && action == GLFW_PRESS)
            {
                _state.Reset();
            }

            if (key == GLFW_KEY_TAB && action == GLFW_PRESS)
            {
                is_editor = !is_editor;
            }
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
            if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS && !_state.Finished())
            {
                const glm::vec4 viewport{ 0.0f, 0.0f, (float)width(), (float)height() };

                auto start = glm::unProject(glm::vec3(cursor_x, height() - cursor_y, -1.0f), _cameraData.view, _cameraData.proj, viewport);
                auto end = glm::unProject(glm::vec3(cursor_x, height() - cursor_y, 1.0f), _cameraData.view, _cameraData.proj, viewport);
                end = start + glm::normalize(end - start) * 1000.0f;

                const btVector3 from(start.x, start.y, start.z);
                const btVector3   to(end.x, end.y, end.z);

                btCollisionWorld::ClosestRayResultCallback result(from, to);
                _world->rayTest(from, to, result);
                if (result.hasHit())
                    _state.Play(result.m_collisionObject->getUserIndex());
            }
        }

        void onRender() override
        {
            Render::OpenGL::Commands::Clear(Render::ClearFlags::Color | Render::ClearFlags::Depth);

            _program.Bind();

            _model = glm::mat4(1.0f);
            _transformUbo.Update(Core::MakeData(&_model));

            if (is_editor)
            {
                _materialUbo.Update(Core::MakeData(&grid_color));

                _physDebugRenderer->Render();
            }
            else
            {
                Render::OpenGL::Commands::Clear(0.42745098039215684f, 0.8823529411764706f, 0.8235294117647058f);
                Render::OpenGL::Commands::Clear(Render::ClearFlags::Color | Render::ClearFlags::Depth);
            }

            _materialAlbedo = glm::vec3(0.0f, 1.0f, 0.0f);
            _materialUbo.Update(Core::MakeData(&grid_color));

            _gridVao.Bind();
            Render::OpenGL::Commands::DrawIndexed(Render::PrimitiveType::Triangles,
                static_cast<uint32_t>(grid_geometry.elements.size()), Render::DataType::UInt);

            for (int i = 0; i < Board::count; ++i)
            {
                const auto piece_type = _state.Board()[i];
                if (piece_type == Board::Piece::Empty)
                    continue;
                _model = glm::translate(glm::mat4(1.0f), glm::vec3(Board::Center(i), 0.0f));

                _transformUbo.Update(Core::MakeData(&_model));

                switch (piece_type)
                {
                case Board::Piece::X:
                {
                    _xVao.Bind();
                    _materialUbo.Update(Core::MakeData(&x_color));
                    Render::OpenGL::Commands::DrawIndexed(Render::PrimitiveType::Triangles,
                        static_cast<uint32_t>(x_geometry.elements.size()), Render::DataType::UInt);

                    break;
                }
                case Board::Piece::O:
                {
                    _oVao.Bind();
                    _materialUbo.Update(Core::MakeData(&o_color));
                    Render::OpenGL::Commands::DrawIndexed(Render::PrimitiveType::Triangles,
                        static_cast<uint32_t>(o_geometry.elements.size()), Render::DataType::UInt);

                    break;
                }
                default:
                    break;
                }
            }
        }

    private:
        //core::data::camera camera_data;

        Assets::AssimpModelLoader _modelLoader{};

        Render::OpenGL::ShaderProgram _program;

        Render::OpenGL::Buffer oVbo;
        Render::OpenGL::Buffer oEbo;
        Render::OpenGL::Buffer xVbo;
        Render::OpenGL::Buffer xEbo;
        Render::OpenGL::Buffer gridVbo;
        Render::OpenGL::Buffer gridEbo;

        Render::OpenGL::VertexArray _oVao{};
        Render::OpenGL::VertexArray _xVao{};
        Render::OpenGL::VertexArray _gridVao{};

        core::data::geometry<glm::vec3, uint32_t>    o_geometry;
        core::data::geometry<glm::vec3, uint32_t>    x_geometry;
        core::data::geometry<glm::vec3, uint32_t> grid_geometry;

        // UBOs
        Render::OpenGL::Buffer _transformUbo;
        Render::OpenGL::Buffer _cameraUbo;
        Render::OpenGL::Buffer _materialUbo;

        Eugenix::Render::Data::Camera _cameraData;

        // UBO data
        glm::mat4 _model{ 1.0f };
        glm::vec3 _materialAlbedo{ 1.0f };
        glm::vec3 x_color{ 1.0f, 0.8392156862745098f, 0.22745098039215686f };
        glm::vec3 o_color{ 0.9686274509803922f, 0.35294117647058826f, 0.35294117647058826f };
        glm::vec3 grid_color{ 1.0f, 0.6627450980392157f, 0.3333333333333333f };

        std::unique_ptr<btDefaultCollisionConfiguration> _configuration;
        std::unique_ptr<btCollisionDispatcher> _dispatcher;
        std::unique_ptr<btDbvtBroadphase> _broadphase;
        std::vector<std::unique_ptr<btCollisionObject>> _collisionObjects;
        std::unique_ptr<btCollisionWorld> _world;
        std::unique_ptr<btCollisionShape> _tileShape;

        std::unique_ptr<PhysicsDebugRenderer> _physDebugRenderer;

        float cursor_x = static_cast<float>(0.0f);
        float cursor_y = static_cast<float>(0.0f);

        using Board = Sandbox::Games::TicTacToe;
        Board _state{};
        bool is_editor = { false };
    };
} // namespace Eugenix
