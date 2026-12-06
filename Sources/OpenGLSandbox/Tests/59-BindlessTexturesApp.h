#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

#include <imgui.h>

#include "App/SandboxApp.h"
#include "Assets/Image.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/Texture2D.h"
#include "Render/OpenGL/VertexArray.h"
#include "TestUtils.h"

namespace Eugenix::BindlessTexturesTutorial
{
    using GetTextureHandle = GLuint64(APIENTRY*)(GLuint texture);
    using MakeTextureHandleResident = void(APIENTRY*)(GLuint64 handle);
    using MakeTextureHandleNonResident = void(APIENTRY*)(GLuint64 handle);
    using IsTextureHandleResident = GLboolean(APIENTRY*)(GLuint64 handle);

    inline constexpr std::string_view vertexShader = R"glsl(
#version 460 core

uniform vec2 center;
uniform vec2 halfSize;
out vec2 uv;

const vec2 corners[6] = vec2[6](
    vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(1.0, 1.0),
    vec2(-1.0, -1.0), vec2(1.0, 1.0), vec2(-1.0, 1.0)
);

void main()
{
    vec2 corner = corners[gl_VertexID];
    uv = corner * 0.5 + 0.5;
    gl_Position = vec4(center + corner * halfSize, 0.0, 1.0);
}
)glsl";

    inline constexpr std::string_view bindlessFragment = R"glsl(
#version 460 core
#extension GL_ARB_bindless_texture : require

layout(std430, binding = 0) readonly buffer TextureHandles
{
    sampler2D textures[];
};

uniform int textureIndex;
in vec2 uv;
out vec4 color;

void main()
{
    color = texture(textures[textureIndex], uv);
}
)glsl";

    inline constexpr std::string_view boundFragment = R"glsl(
#version 460 core

uniform sampler2D image;
in vec2 uv;
out vec4 color;

void main()
{
    color = texture(image, uv);
}
)glsl";
}

namespace Eugenix
{
    class OGLDevBindlessTextures59App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _boundProgram = MakeShaderProgram(
                BindlessTexturesTutorial::vertexShader,
                BindlessTexturesTutorial::boundFragment
            );
            _vertexArray.Create();
            createTextures();
            initializeBindless();
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            if (_animate)
            {
                _animationTime += deltaTime;
                if (_animationTime >= 0.75f)
                {
                    _animationTime = std::fmod(_animationTime, 0.75f);
                    _firstTexture = (_firstTexture + 1) % textureCount;
                }
            }
        }

        void onRender() override
        {
            glViewport(0, 0, width(), height());
            glDisable(GL_DEPTH_TEST);
            glDisable(GL_CULL_FACE);
            glDisable(GL_BLEND);
            glClearColor(0.06f, 0.08f, 0.12f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

            const bool bindless = _available && _useBindless;
            auto& program = bindless ? _bindlessProgram : _boundProgram;
            program.Bind();
            if (bindless)
            {
                glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, _handlesBuffer.NativeHandle());
            }
            else
            {
                program.SetUniform("image", 0);
            }

            const float aspect = float(width()) / float(height());
            const float halfWidth = 0.22f;
            const glm::vec2 halfSize(halfWidth, halfWidth * aspect);
            _vertexArray.Bind();
            for (int i = 0; i < textureCount; ++i)
            {
                const int index = (_firstTexture + i) % textureCount;
                const glm::vec2 center(
                    i % 2 == 0 ? -0.30f : 0.30f,
                    i / 2 == 0 ? 0.36f : -0.36f
                );
                program.SetUniform("center", center);
                program.SetUniform("halfSize", halfSize);
                if (bindless)
                {
                    // The index is uniform for each draw, as required by ARB_bindless_texture.
                    program.SetUniform("textureIndex", index);
                }
                else
                {
                    _textures[index].Bind(0);
                }
                glDrawArrays(GL_TRIANGLES, 0, 6);
            }
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(430.0f, 170.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 59: Bindless textures");
            ImGui::Text("Bindless path: %s", _available ? "available" : "unavailable");
            if (!_available)
            {
                ImGui::TextWrapped("%s", _unavailableReason.c_str());
            }
            ImGui::BeginDisabled(!_available);
            ImGui::Checkbox("Use bindless handles", &_useBindless);
            ImGui::EndDisabled();
            ImGui::Checkbox("Animate texture selection", &_animate);
            ImGui::SliderInt("First texture", &_firstTexture, 0, textureCount - 1);
            ImGui::TextUnformatted("Four draws; texture index is uniform per draw.");
            ImGui::End();
        }

        void onCleanup() override
        {
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
            releaseHandles();
            _handlesBuffer.Destroy();
            for (auto& texture : _textures)
            {
                texture.Destroy();
            }
            _vertexArray.Destroy();
            _boundProgram.Destroy();
            _bindlessProgram.Destroy();
        }

    private:
        void createTextures()
        {
            using namespace Render;

            constexpr int size = 128;
            const std::array<glm::vec3, textureCount> palette =
            {{
                { 0.95f, 0.28f, 0.22f },
                { 0.20f, 0.68f, 0.95f },
                { 0.30f, 0.83f, 0.40f },
                { 0.95f, 0.70f, 0.18f }
            }};
            for (int index = 0; index < textureCount; ++index)
            {
                auto image = Assets::MakeEmptyImage(size, size, 4);
                for (int y = 0; y < size; ++y)
                {
                    for (int x = 0; x < size; ++x)
                    {
                        bool bright = false;
                        switch (index)
                        {
                        case 0: bright = (x / 16 + y / 16) % 2 == 0; break;
                        case 1: bright = (x / 12) % 2 == 0; break;
                        case 2: bright = (y / 12) % 2 == 0; break;
                        default: bright = ((x + y) / 16) % 2 == 0; break;
                        }
                        const float shade = bright ? 1.0f : 0.30f;
                        auto* pixel = image.pixels.get() + (y * size + x) * 4;
                        pixel[0] = static_cast<uint8_t>(palette[index].r * shade * 255.0f);
                        pixel[1] = static_cast<uint8_t>(palette[index].g * shade * 255.0f);
                        pixel[2] = static_cast<uint8_t>(palette[index].b * shade * 255.0f);
                        pixel[3] = 255;
                    }
                }
                _textures[index].Create();
                _textures[index].Upload(
                    image,
                    { .colorSpace = TextureColorSpace::Linear, .mipLevels = 1, .generateMipmaps = false }
                );
                const auto texture = _textures[index].NativeHandle();
                glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTextureParameteri(texture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTextureParameteri(texture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            }
        }

        void initializeBindless()
        {
            using namespace BindlessTexturesTutorial;

            if (!glfwExtensionSupported("GL_ARB_bindless_texture"))
            {
                _unavailableReason = "Extension not supported; using texture units.";
                return;
            }
            _getHandle = reinterpret_cast<GetTextureHandle>(glfwGetProcAddress("glGetTextureHandleARB"));
            _makeResident = reinterpret_cast<MakeTextureHandleResident>(glfwGetProcAddress("glMakeTextureHandleResidentARB"));
            _makeNonResident = reinterpret_cast<MakeTextureHandleNonResident>(glfwGetProcAddress("glMakeTextureHandleNonResidentARB"));
            _isResident = reinterpret_cast<IsTextureHandleResident>(glfwGetProcAddress("glIsTextureHandleResidentARB"));
            if (!_getHandle || !_makeResident || !_makeNonResident || !_isResident)
            {
                _unavailableReason = "Extension entry points unavailable; using texture units.";
                return;
            }

            try
            {
                _bindlessProgram = MakeShaderProgram(vertexShader, bindlessFragment);
                for (int i = 0; i < textureCount; ++i)
                {
                    _handles[i] = _getHandle(_textures[i].NativeHandle());
                    if (_handles[i] == 0)
                    {
                        throw std::runtime_error("Failed to obtain texture handle");
                    }
                    _makeResident(_handles[i]);
                    if (_isResident(_handles[i]) != GL_TRUE)
                    {
                        throw std::runtime_error("Failed to make texture handle resident");
                    }
                    ++_residentCount;
                }
                _handlesBuffer.Create();
                _handlesBuffer.Storage({ _handles.data(), sizeof(_handles) });
                _available = true;
                _useBindless = true;
            }
            catch (const std::exception& error)
            {
                releaseHandles();
                _unavailableReason = std::string("Bindless initialization failed: ") + error.what();
            }
        }

        void releaseHandles()
        {
            if (_residentCount > 0)
            {
                // Ensure submitted draws have finished before handles become non-resident.
                glFinish();
                for (int i = 0; i < _residentCount; ++i)
                {
                    _makeNonResident(_handles[i]);
                }
                _residentCount = 0;
            }
        }

        static constexpr int textureCount = 4;
        static_assert(sizeof(GLuint64) == 8);

        std::array<Render::OpenGL::Texture2D, textureCount> _textures;
        std::array<GLuint64, textureCount> _handles{};
        Render::OpenGL::Buffer _handlesBuffer;
        Render::OpenGL::VertexArray _vertexArray;
        Render::OpenGL::ShaderProgram _boundProgram;
        Render::OpenGL::ShaderProgram _bindlessProgram;
        BindlessTexturesTutorial::GetTextureHandle _getHandle{};
        BindlessTexturesTutorial::MakeTextureHandleResident _makeResident{};
        BindlessTexturesTutorial::MakeTextureHandleNonResident _makeNonResident{};
        BindlessTexturesTutorial::IsTextureHandleResident _isResident{};
        std::string _unavailableReason;
        float _animationTime{};
        int _residentCount{};
        int _firstTexture{};
        bool _available{};
        bool _useBindless{};
        bool _animate{ true };
    };
}
