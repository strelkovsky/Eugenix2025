#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{

    class OGLDevCubemap56App final : public RasterLesson
    {
      public:
        OGLDevCubemap56App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::mat4 inverseProjection{};
            alignas(16) glm::mat4 inverseView{};
            alignas(16) int displayMode{};
        };
        Pass<ProgramParams> _program{{"CubemapConversion.vert", "CubemapConversion.frag"}};
        static constexpr float pi = 3.14159265358979323846f;
        static glm::vec3 samplePanorama(const std::vector<uint8_t>& image, int w, int h,
                                        const glm::vec3& direction)
        {
            const float u = std::atan2(direction.z, direction.x) / (2.0f * pi) + 0.5f;
            const float v = std::asin(std::clamp(direction.y, -1.0f, 1.0f)) / pi + 0.5f;
            const float x = u * w - 0.5f;
            const float y = v * h - 0.5f;
            const int x0 = static_cast<int>(std::floor(x));
            const int y0 = static_cast<int>(std::floor(y));
            const float fx = x - std::floor(x);
            const float fy = y - std::floor(y);

            const auto texel = [&](int px, int py)
            {
                px = (px % w + w) % w;
                py = std::clamp(py, 0, h - 1);
                const auto* pixel = image.data() + (py * w + px) * 4;
                return glm::vec3(pixel[0], pixel[1], pixel[2]) / 255.0f;
            };

            const auto bottom = glm::mix(texel(x0, y0), texel(x0 + 1, y0), fx);
            const auto top = glm::mix(texel(x0, y0 + 1), texel(x0 + 1, y0 + 1), fx);
            return glm::mix(bottom, top, fy);
        }

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createTextures());
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
        }

        Result<> drawSample() override
        {

            clearColor(0.0f, 0.0f, 0.0f, 1.0f);
            start();

            const auto projection =
                perspectiveNO(glm::radians(65.0f), float(width()) / float(height()), 0.1f, 100.0f);
            use(_program);
            _program.params.inverseProjection = glm::inverse(projection);
            _program.params.inverseView = glm::inverse(_camera.CalculateViewMatrix());

            _program.params.displayMode = _displayMode;
            bindings.textures[0] = _panorama;
            bindings.textures[1] = _cubemap;
            select(_vertexArray);
            EX_TRY(vertices(3));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(390.0f, 130.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 56: Cubemap conversion");
            const char* modes[] = {"Split comparison", "Panorama", "Cubemap"};
            ImGui::SetNextItemWidth(160.0f);
            ImGui::Combo("Display", &_displayMode, modes, IM_ARRAYSIZE(modes));
            ImGui::TextUnformatted("Left: panorama. Right: generated cubemap.");
            ImGui::TextUnformatted("Hold RMB to look around; WASD / Q,E: move.");
            ImGui::TextUnformatted("The background responds to rotation only.");
            ImGui::End();
            return {};
        }

      private:
        Result<> createTextures()
        {

            constexpr int panoramaWidth = 1024;
            constexpr int panoramaHeight = 512;
            constexpr int faceSize = 256;
            std::vector<uint8_t> image(panoramaWidth * panoramaHeight * 4);

            for (int y = 0; y < panoramaHeight; ++y)
            {
                const float v = (float(y) + 0.5f) / panoramaHeight;
                const float latitude = (v - 0.5f) * pi;
                for (int x = 0; x < panoramaWidth; ++x)
                {
                    const float u = (float(x) + 0.5f) / panoramaWidth;
                    const float longitude = (u - 0.5f) * 2.0f * pi;
                    const float horizon = 0.48f + 0.035f * std::sin(longitude * 5.0f) +
                                          0.018f * std::sin(longitude * 11.0f + 0.4f);
                    const float height = std::clamp((v - horizon) * 4.0f, 0.0f, 1.0f);
                    glm::vec3 color = v < horizon ? glm::vec3(0.15f, 0.27f, 0.18f)
                                                  : glm::mix(glm::vec3(0.85f, 0.71f, 0.51f),
                                                             glm::vec3(0.15f, 0.39f, 0.70f), height);
                    const glm::vec3 dir(std::cos(latitude) * std::cos(longitude), std::sin(latitude),
                                        std::cos(latitude) * std::sin(longitude));
                    const float sun = std::pow(
                        std::max(glm::dot(dir, glm::normalize(glm::vec3(0.5f, 0.42f, -0.75f))), 0.0f),
                        400.0f);
                    color = glm::mix(color, glm::vec3(1.0f, 0.96f, 0.78f), sun);
                    const float marker = std::pow(std::max(std::cos(longitude * 6.0f), 0.0f), 60.0f);
                    if (v > horizon && v < horizon + 0.12f)
                    {
                        color = glm::mix(color, glm::vec3(0.92f, 0.20f, 0.12f), marker * 0.8f);
                    }
                    auto* pixel = image.data() + (y * panoramaWidth + x) * 4;
                    pixel[0] = static_cast<uint8_t>(std::clamp(color.r, 0.0f, 1.0f) * 255.0f);
                    pixel[1] = static_cast<uint8_t>(std::clamp(color.g, 0.0f, 1.0f) * 255.0f);
                    pixel[2] = static_cast<uint8_t>(std::clamp(color.b, 0.0f, 1.0f) * 255.0f);
                    pixel[3] = 255;
                }
            }

            std::vector<uint8_t> data(6 * faceSize * faceSize * 4);
            for (int face = 0; face < 6; ++face)
            {

                for (int y = 0; y < faceSize; ++y)
                {
                    const float t = 2.0f * (float(y) + 0.5f) / faceSize - 1.0f;
                    for (int x = 0; x < faceSize; ++x)
                    {
                        const float s = 2.0f * (float(x) + 0.5f) / faceSize - 1.0f;
                        const auto color =
                            samplePanorama(image, panoramaWidth, panoramaHeight, faceDirection(face, s, t));
                        auto* pixel = data.data() + face * faceSize * faceSize * 4 + (y * faceSize + x) * 4;
                        pixel[0] = static_cast<uint8_t>(std::clamp(color.r, 0.0f, 1.0f) * 255.0f);
                        pixel[1] = static_cast<uint8_t>(std::clamp(color.g, 0.0f, 1.0f) * 255.0f);
                        pixel[2] = static_cast<uint8_t>(std::clamp(color.b, 0.0f, 1.0f) * 255.0f);
                        pixel[3] = 255;
                    }
                }
            }

            EX_ASSIGN(_panorama, pixels(panoramaWidth, panoramaHeight, VK_FORMAT_R8G8B8A8_UNORM, image.data(),
                                        image.size()));
            _panorama->panorama = true;

            EX_ASSIGN(_cubemap, texture({faceSize, faceSize}, VK_FORMAT_R8G8B8A8_UNORM, 6));
            EX_TRY(queueUpload(_cubemap, data.data(), data.size()));
            return {};
        }

        Camera _camera{glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, 0.0f, 3.0f, 0.12f};
        Mesh _vertexArray;

        Texture* _panorama{};
        Texture* _cubemap{};
        int _displayMode{};
    };
} // namespace Eugenix::Vulkan::Tutorial
