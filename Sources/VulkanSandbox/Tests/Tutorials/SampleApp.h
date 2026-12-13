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

        virtual Result<> prepareSample()
        {
            return {};
        }
        bool targetsDirty{};
        Result<> refreshTargets()
        {
            if (targetsDirty)
            {
                EX_TRY(resize());
                targetsDirty = false;
            }
            return {};
        }
        virtual Result<> resizeSample()
        {
            return {};
        }
        virtual Result<> drawSample() = 0;
        virtual Result<> drawGui()
        {
            return {};
        }
        virtual Result<> present()
        {
            EX_TRY(fullscreen("present.frag", {.textures = {result}}));
            return {};
        }

        float elapsed{}, delta{};
        float yaw{}, pitch{}, fov = 45;
        int mode{};
        bool enabled = true;
        vec3 focus{};

        Buffer *cube{}, *floorMesh{}, *plane{};
        Texture *color{}, *depth{}, *result{};

        Result<Buffer*> mesh(const Vertices& v)
        {
            return storage(sizeof(Vertex) * v.size(), v.data());
        }

        uint32_t size(Buffer* v) const
        {
            return uint32_t(v->size() / sizeof(Vertex));
        }

        Result<> queueUpload(Texture* t, const void* bytes, size_t length)
        {
            auto& source = staging.emplace_back();
            EX_TRY(source.init(_device, _deviceMemoryProperties, length, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                               bytes));
            uploads.emplace_back(t, &source);
            return {};
        }
        Result<Texture*> pixels(uint32_t w, uint32_t h, VkFormat format, const void* bytes, size_t length,
                                bool mipmaps = false)
        {
            const auto levels = mipmaps ? std::bit_width(std::max(w, h)) : 1u;
            auto tResult = texture({w, h}, format, 1, VK_SAMPLE_COUNT_1_BIT, levels);
            if (!tResult)
                return std::unexpected(std::move(tResult.error()));
            auto t = std::move(*tResult);
            EX_TRY(queueUpload(t, bytes, length));
            return t;
        }

        static bool fileExists(const fs::path& path)
        {
            std::error_code ec;
            return fs::exists(path, ec);
        }

        Result<Texture*> loadMap(const fs::path& path, bool srgb, bool mipmaps = false)
        {
            int w, h, n;
            std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> data(
                stbi_load(path.string().c_str(), &w, &h, &n, 4), stbi_image_free);
            if (!data)
                return fail(ErrorKind::Asset, "Missing image: " + path.string());
            return pixels(w, h, srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM, data.get(),
                          size_t(w) * h * 4, mipmaps);
        }

        Result<> object(Buffer* data, mat4 transform, vec4 tint, int kind = 0, Program p = {}, Inputs in = {})
        {
            in.vertices = data;
            Push pushData;
            pushData.model = transform;
            pushData.color = tint;
            pushData.mode.x = kind;

            EX_TRY(draw(p, in, pushData, size(data)));
            return {};
        }

        Result<> fullscreen(std::string fragment, Inputs inputs = {}, Push data = {},
                            Blend blend = Blend::Opaque)
        {
            Program p{"screen.vert", fragment};
            p.blend = blend;
            p.depthWrite = false;
            EX_TRY(draw(p, inputs, data, 3));
            return {};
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

        Result<> prepare() final
        {
            EX_TRY(prepareSample());
            permanentImages = images.size();
            return {};
        }

        Result<> resize() final
        {
            targetBuffers.clear();
            while (images.size() > permanentImages)
                images.pop_back();
            EX_ASSIGN(color, texture(extent));
            EX_ASSIGN(depth, texture(extent, depthFormat));

            EX_TRY(resizeSample());
            return {};
        }

        void onUpdate(float dt) override
        {
            delta = std::min(dt, .1f);
            elapsed += delta;
        }

        Result<> controls() override
        {
            auto& io = ImGui::GetIO();
            EX_TRY(drawGui());
            vec3 eye = updateCamera(io);
            mat4 projection = perspectiveRH(radians(fov), float(extent.width) / extent.height, .1f, 100.f);
            projection[1][1] *= -1;
            scene.vp = projection * lookAtRH(eye, focus, vec3(0, 1, 0));
            scene.inverseVP = inverse(scene.vp);
            scene.eye = vec4(eye, 1);
            scene.options = {shaderVariant, mode, 0, 0};
            return {};
        }

        Result<> render() final
        {
            for (auto [target, source] : uploads)
                target->upload(cmd, *source);
            uploads.clear();
            result = color;

            EX_TRY(drawSample());
            sample(result);
            begin({&screen});
            EX_TRY(present());
            end();
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
