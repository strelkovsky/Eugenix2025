#pragma once
#include "Geometry.h"
#include <bit>

namespace Eugenix::Vulkan::Tutorial
{
#include "lessons.glsl"

    class SampleApp : public Renderer
    {
      protected:
        SampleApp(const char* title, int variant, int frames) : Renderer(AppConfig{}), shaderVariant(variant)
        {
            _config.window = {title, 1024, 768};
            auto& vk = _config.vulkan;
            vk.apiVersion = VK_API_VERSION_1_3;
            vk.enableDynamicRendering = true;
            vk.synchronization2 = true;
            vk.waitIdlePerFrame = false;
            vk.cleanupPartialInit = true;
            frameLimit = frames;
        }

        virtual void prepareSample() {}
        bool targetsDirty{};
        void refreshTargets()
        {
            if (targetsDirty)
            {
                resize();
                targetsDirty = false;
            }
        }
        virtual void resizeSample() {}
        virtual void drawSample() = 0;
        virtual void drawGui() {}
        virtual void present()
        {
            fullscreen("present.frag", {.textures = {result}});
        }

        float elapsed{}, delta{};
        float yaw{}, pitch{}, fov = 45;
        int mode{};
        bool enabled = true;
        vec3 focus{};

        Buffer *cube{}, *floorMesh{}, *plane{};
        Texture *color{}, *depth{}, *result{};

        Buffer* mesh(const Vertices& v)
        {
            return storage(sizeof(Vertex) * v.size(), v.data());
        }

        uint32_t size(Buffer* v) const
        {
            return uint32_t(v->size() / sizeof(Vertex));
        }

        void queueUpload(Texture* t, const void* bytes, size_t length)
        {
            auto& source = staging.emplace_back(_device, _deviceMemoryProperties, length,
                                                VK_BUFFER_USAGE_TRANSFER_SRC_BIT, bytes);
            uploads.emplace_back(t, &source);
        }
        Texture* pixels(uint32_t w, uint32_t h, VkFormat format, const void* bytes, size_t length,
                        bool mipmaps = false)
        {
            const auto levels = mipmaps ? std::bit_width(std::max(w, h)) : 1u;
            auto t = texture({w, h}, format, 1, VK_SAMPLE_COUNT_1_BIT, levels);
            queueUpload(t, bytes, length);
            return t;
        }

        Texture* loadMap(const fs::path& path, bool srgb, bool mipmaps = false)
        {
            int w, h, n;
            std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> data(
                stbi_load(path.string().c_str(), &w, &h, &n, 4), stbi_image_free);
            if (!data)
                throw std::runtime_error("Missing image: " + path.string());
            return pixels(w, h, srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM, data.get(),
                          size_t(w) * h * 4, mipmaps);
        }

        void object(Buffer* data, mat4 transform, vec4 tint, int kind = 0, Program p = {}, Inputs in = {})
        {
            in.vertices = data;
            Push pushData;
            pushData.model = transform;
            pushData.color = tint;
            pushData.mode.x = kind;

            draw(p, in, pushData, size(data));
        }

        void fullscreen(std::string fragment, Inputs inputs = {}, Push data = {}, Blend blend = Blend::Opaque)
        {
            Program p{"screen.vert", fragment};
            p.blend = blend;
            p.depthWrite = false;
            draw(p, inputs, data, 3);
        }

        void toggle(const char* name)
        {
            ImGui::Checkbox(name, &enabled);
        }

        void options(const char* label, const char* values)
        {
            ImGui::Combo(label, &mode, values);
        }

        virtual vec3 updateCamera(ImGuiIO&)
        {
            return {};
        }

      private:
        const int shaderVariant;
        std::vector<std::pair<Texture*, Buffer*>> uploads;
        size_t permanentImages{};

        void prepare() final
        {
            prepareSample();
            permanentImages = images.size();
        }

        void resize() final
        {
            targetBuffers.clear();
            while (images.size() > permanentImages)
                images.pop_back();
            color = texture(extent);
            depth = texture(extent, depthFormat);

            resizeSample();
        }

        void onUpdate(float dt) override
        {
            delta = std::min(dt, .1f);
            elapsed += delta;
        }

        void controls() override
        {
            auto& io = ImGui::GetIO();
            drawGui();
            vec3 eye = updateCamera(io);
            mat4 projection = perspectiveRH(radians(fov), float(extent.width) / extent.height, .1f, 100.f);
            projection[1][1] *= -1;
            scene.vp = projection * lookAtRH(eye, focus, vec3(0, 1, 0));
            scene.inverseVP = inverse(scene.vp);
            scene.eye = vec4(eye, 1);
            scene.options = {shaderVariant, mode, 0, 0};
        }

        void render() final
        {
            for (auto [target, source] : uploads)
                target->upload(cmd, *source);
            uploads.clear();
            result = color;

            drawSample();
            sample(result);
            begin({&screen});
            present();
            end();
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
