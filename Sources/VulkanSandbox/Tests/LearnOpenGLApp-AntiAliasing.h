#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/Scenes/Lighting.h"
#include "SandboxCommon/UI/LearnOpenGL/Advanced.h"

namespace Eugenix::Vulkan::Tutorial
{
    class LearnOpenGLAntiAliasingApp final : public RasterLesson
    {
      public:
        LearnOpenGLAntiAliasingApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) SceneProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 tint{};
            alignas(16) int checker{};
        };
        Pass<SceneProgramParams> _sceneProgram{
            {"AntiAliasing_sceneProgram.vert", "AntiAliasing_sceneProgram.frag"}};
        struct alignas(16) ScreenProgramParams
        {
            alignas(16) int viewMode{};
            alignas(16) int hasMSAA{};
            alignas(16) float screenWidth{};
        };
        Pass<ScreenProgramParams> _screenProgram{
            {"AntiAliasing_screenProgram.vert", "AntiAliasing_screenProgram.frag"}};
        Result<> resizeSample() override
        {
            _targetWidth = std::max(1, width() >> _settings.resolutionIndex);
            _targetHeight = std::max(1, height() >> _settings.resolutionIndex);
            VkExtent2D size{uint32_t(_targetWidth), uint32_t(_targetHeight)};
            EX_ASSIGN(_single, texture(size, VK_FORMAT_R8G8B8A8_UNORM));
            _single->nearest = true;
            EX_ASSIGN(_singleZ, texture(size, depthFormat));
            _resolved = _single;
            if (!_supportedSamples.empty())
            {
                auto samples = VkSampleCountFlagBits(_supportedSamples[_settings.sampleIndex]);
                EX_ASSIGN(_multi, texture(size, VK_FORMAT_R8G8B8A8_UNORM, 1, samples));
                EX_ASSIGN(_multiZ, texture(size, depthFormat, 1, samples));
                EX_ASSIGN(_resolved, texture(size, VK_FORMAT_R8G8B8A8_UNORM));
                _resolved->nearest = true;
            }
            return {};
        }

      protected:
        Result<> prepareSample() override
        {
            encodedOutput = true;

            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(_physicalDevice, &props);
            auto supported = props.limits.framebufferColorSampleCounts &
                             props.limits.framebufferDepthSampleCounts &
                             props.limits.framebufferStencilSampleCounts;
            for (int n : {2, 4, 8, 16, 32, 64})
                if (supported & n)
                    _supportedSamples.push_back(n);
            for (size_t i = 0; i < _supportedSamples.size(); ++i)
            {
                if (_supportedSamples[i] == 4)
                {
                    _settings.sampleIndex = static_cast<int>(i);
                }
            }

            EX_TRY(uploadGeometry(Geometry::CreateBox(2, 2, 2), Geometry::VertexFormat::PositionNormal,
                                  _meshArray, _indexCount));
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_settings.animate)
            {
                _angle += deltaTime * 0.4f;
            }
        }

        Result<> drawSample() override
        {
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(_targetWidth) / float(_targetHeight), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();

            use(_sceneProgram);
            _sceneProgram.params.viewProjection = viewProjection;
            select(_meshArray);

            clearColor(0.015f, 0.025f, 0.05f, 1.0f);
            begin({_single}, _singleZ);
            EX_TRY(drawScene());
            end();
            sample(_single);
            if (!_supportedSamples.empty())
            {
                begin({_multi}, _multiZ, false, _resolved);
                EX_TRY(drawScene());
                end();
                sample(_resolved);
            }
            begin({color});
            bindings.textures = {_single, _resolved};
            use(_screenProgram);
            _screenProgram.params.viewMode = _settings.viewMode;
            _screenProgram.params.hasMSAA = !_supportedSamples.empty();
            _screenProgram.params.screenWidth = float(width());
            select(_screenArray);
            EX_TRY(vertices(3));
            end();
            return {};
        }

        Result<> drawGui() override
        {
            if (Sandbox::UI::DrawAntiAliasing(_settings, _supportedSamples, _targetWidth, _targetHeight))
                targetsDirty = true;
            return {};
        }

      private:
        Result<> drawScene()
        {
            clearColor(0.015f, 0.025f, 0.05f, 1.0f);

            for (const auto& object : Sandbox::Scenes::AntiAliasing(_angle, _settings.checker))
            {
                _sceneProgram.params.model = object.model;
                _sceneProgram.params.tint = object.color;
                _sceneProgram.params.checker = object.surface == Sandbox::Scenes::Surface::Checker;
                EX_TRY(indexed(_indexCount));
            }
            return {};
        }

        Camera _camera{
            glm::vec3(3.0f, 2.0f, 7.0f), glm::vec3(0.0f, 1.0f, 0.0f), -113.0f, -14.0f, 3.0f, 0.12f};
        Mesh _meshArray;
        Mesh _screenArray;

        Texture *_single{}, *_multi{}, *_resolved{}, *_singleZ{}, *_multiZ{};
        std::vector<int> _supportedSamples;
        uint32_t _indexCount{};
        Sandbox::UI::AntiAliasingSettings _settings;
        int _targetWidth{};
        int _targetHeight{};
        float _angle{0.4f};
    };
} // namespace Eugenix::Vulkan::Tutorial
