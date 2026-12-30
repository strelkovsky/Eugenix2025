#pragma once
#include "Geometry.h"
#include "SandboxCommon/Assets/Skybox.h"
#include "SandboxCommon/Assets/MaterialMap.h"
#include "Engine/Scene/Camera.h"
#include <bit>
#include "Render/Vulkan/ImageData.h"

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
            vk.memoryBudget = true;
            vk.enableDynamicRendering = true;
            vk.synchronization2 = true;
            setFrameLimit(frames);
        }

        virtual Status prepareSample()
        {
            return {};
        }
        bool targetsDirty{}, flipTargetPreviews{};
        Status refreshTargets()
        {
            if (targetsDirty)
            {
                EX_TRY(waitForFrames());
                EX_TRY(resize());
                targetsDirty = false;
            }
            return {};
        }
        // Camera attachments may be smaller than the swapchain. Presentation stays native.
        virtual VkExtent2D cameraExtent() const { return extent; }

        bool cameraScaled() const
        {
            return color->extent.width != extent.width || color->extent.height != extent.height;
        }

        virtual Status resizeSample()
        {
            return {};
        }
        virtual Status drawSample() = 0;
        virtual Status drawGui()
        {
            return {};
        }
        virtual Status present()
        {
            EX_TRY(fullscreen("present.frag", {.textures = {result}}));
            return {};
        }

        float elapsed{}, delta{};
        float fov = 45;
        int mode{};
        bool enabled = true;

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

        // A lazy, window-independent texture belongs before the resize targets. Prepending
        // to the deque preserves all pointers handed out during prepareSample() and resize().
        Result<Texture*> persistentTexture(VkExtent2D size, VkFormat format, uint32_t layers = 1,
                                           uint32_t levels = 1, std::source_location origin = std::source_location::current())
        {
            auto& item = images.emplace_front();
            EX_TRY(item.init(_vk, size, format, layers, VK_SAMPLE_COUNT_1_BIT,
                             levels, imageBarriers, 0, origin));
            ++permanentImages;
            return &item;
        }

        Result<Texture*> persistentVolume(VkExtent3D size, VkFormat format)
        {
            auto& item = images.emplace_front();
            EX_TRY(item.initVolume(_vk, size, format, imageBarriers));
            ++permanentImages;
            return &item;
        }

        Result<Texture*> pixels(uint32_t w, uint32_t h, VkFormat format, const void* bytes, size_t length,
                                bool mipmaps = false, uint32_t layers = 1)
        {
            const auto levels = mipmaps ? std::bit_width(std::max(w, h)) : 1u;
            auto tResult = texture({w, h}, format, layers, VK_SAMPLE_COUNT_1_BIT, levels);
            if (!tResult)
                return std::unexpected(std::move(tResult.error()));
            auto t = std::move(*tResult);
            EX_TRY(queueUpload(t, bytes, length));
            return t;
        }

        Result<Texture*> pixels(const Imaging::ImageData& image, VkFormat format, bool mipmaps = false)
        {
            const bool rgba = format == VK_FORMAT_R8G8B8A8_UNORM || format == VK_FORMAT_R8G8B8A8_SRGB;
            if (!image.Valid() || (image.channels == 4 ? !rgba : format != VK_FORMAT_R8_UNORM))
                return fail(ErrorKind::InvalidState, "Image data does not match the texture format");

            return pixels(image.width, image.height, format, image.pixels.data(), image.pixels.size(),
                          mipmaps, image.layers);
        }

        Result<Texture*> loadCubemap(const Assets::CubemapPaths& paths)
        {
            auto cube = Assets::LoadCubemap(paths);
            if (!cube)
                return fail(ErrorKind::Asset, cube.error());
            return pixels(*cube, VK_FORMAT_R8G8B8A8_UNORM);
        }

        static bool fileExists(const fs::path& path)
        {
            std::error_code ec;
            return fs::exists(path, ec);
        }

        Result<Texture*> loadMap(const fs::path& path, bool srgb, bool mipmaps = false)
        {
            ImageData image;
            EX_ASSIGN(image, loadRgba(path));
            return pixels(image.width, image.height,
                          srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM, image.pixels.get(),
                          image.size(), mipmaps);
        }

        Result<Texture*> loadMaterialMap(const Sandbox::MaterialMap& map)
        {
            Texture* texture{};
            EX_ASSIGN(texture, loadMap(map.path, map.srgb, true));
            texture->repeat = true;
            return texture;
        }

        Status object(Buffer* data, mat4 transform, vec4 tint, int kind = 0, Program p = {}, Inputs in = {})
        {
            in.vertices = data;
            Push pushData;
            pushData.model = transform;
            pushData.color = tint;
            pushData.mode.x = kind;

            EX_TRY(draw(p, in, pushData, size(data)));
            return {};
        }

        Status fullscreen(std::string fragment, Inputs inputs = {}, Push data = {},
                            Blend blend = Blend::Opaque)
        {
            Program p{"screen.vert", fragment};
            p.blend = blend;
            p.depthWrite = false;
            EX_TRY(draw(p, inputs, data, 3));
            return {};
        }

        Status fullscreenPass(std::initializer_list<Texture*> colors, std::string fragment, Inputs inputs = {},
                              Push data = {}, Blend blend = Blend::Opaque, bool load = false)
        {
            auto scope = scopedPass();
            EX_TRY(scope.begin(colors, nullptr, load));
            return fullscreen(std::move(fragment), inputs, data, blend);
        }

        void toggle(const char* name)
        {
            ImGui::Checkbox(name, &enabled);
        }

        void options(const char* label, const char* values)
        {
            ImGui::Combo(label, &mode, values);
        }

        virtual Eugenix::Scene::Camera updateCamera(ImGuiIO&)
        {
            return {};
        }

      private:
        virtual void sampleResources(ResourceCatalog&) {}

        void resources(ResourceCatalog& list) final
        {
            sampleResources(list);
            list.add("Scene color", color);
            list.add("Scene depth", depth);
            list.add("Scene uniforms", uniforms);
            list.add("Draw uniforms", &drawUniforms[_frameIndex].buffer());
            size_t i = 0;
            for (auto& image : images)
            {
                if (flipTargetPreviews && i >= permanentImages && image.layers == 1 && image.slices() == 1)
                    list.flipped.insert(&image);
                const auto kind = i < permanentImages ? "Texture" : "Target";
                list.add(std::format("{} {}", kind, i++), &image);
            }
            // The partner in each pair is reserved for the other frame in flight.
            for (auto [current, next] : frameBuffers)
                list.known.insert(next);
            i = 0;
            for (auto& buffer : buffers)
                list.add(std::format("{} {}", ResourceCatalog::type(buffer), i++), &buffer);
            i = 0;
            for (auto& buffer : targetBuffers)
                list.add(std::format("Target buffer {}", i++), &buffer);
        }

        const int shaderVariant;
        size_t permanentImages{};

        Status prepare() final
        {
            EX_TRY(prepareSample());
            permanentImages = images.size();
            return {};
        }

        Status resize() final
        {
            if (heaps)
                heaps->invalidate();
            targetBuffers.clear();
            while (images.size() > permanentImages)
                images.pop_back();
            const auto size = cameraExtent();
            EX_ASSIGN(color, texture(size));
            EX_ASSIGN(depth, texture(size, depthFormat));

            EX_TRY(resizeSample());
            return {};
        }

        void onUpdate(float dt) override
        {
            delta = std::min(dt, .1f);
            elapsed += delta;
        }

        Status controls() override
        {
            auto& io = ImGui::GetIO();
            EX_TRY(drawGui());
            const auto camera = updateCamera(io);
            mat4 projection = perspectiveRH(radians(fov), float(extent.width) / extent.height, .1f, 100.f);
            projection[1][1] *= -1;
            scene.vp = projection * camera.View();
            scene.inverseVP = inverse(scene.vp);
            scene.eye = vec4(camera.Position(), 1);
            scene.options = {shaderVariant, mode, 0, 0};
            return {};
        }

        Status render() final
        {
            result = color;

            EX_TRY(finishSample(drawSample()));
            sample(result);
            auto scope = scopedPass();
            EX_TRY(scope.begin({&screen}));
            EX_TRY(present());
            if (_queueDebug.lines.LineCount())
            {
                auto vp = _queueDebug.display;
                // RasterLesson flips Y in lessonPresent and maps [-1,1] to [0,1] in the vertex shader.
                // The native Color Blending projection already includes both conversions.
                if (_queueDebug.nearClip == Math::Frustum::NearNO)
                    for (int i = 0; i < 4; ++i)
                    {
                        vp[i].y = -vp[i].y;
                        vp[i].z = .5f * (vp[i].z + vp[i].w);
                    }
                EX_TRY(drawDebug(_queueDebug.lines, vp, _queueDebug.fourViews));
            }
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
