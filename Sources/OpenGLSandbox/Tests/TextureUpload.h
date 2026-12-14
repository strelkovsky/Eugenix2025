#pragma once

#include "Engine/Assets/Cubemap.h"
#include "Core/Log.h"
#include "SandboxCommon/Assets/MaterialMap.h"
#include "Render/OpenGL/Texture2D.h"
#include "Render/OpenGL/TextureCubemap.h"
#include <cassert>

namespace Eugenix::Tutorial
{
    struct TextureOptions
    {
        Render::TextureColorSpace colorSpace = Render::TextureColorSpace::Linear;
        bool mipmaps = false;
        GLenum filter = GL_LINEAR;
        GLenum wrapS = GL_REPEAT;
        GLenum wrapT = GL_REPEAT;
    };

    inline void UploadTexture(Render::OpenGL::Texture2D& texture, int width, int height, int channels,
                              const uint8_t* pixels, TextureOptions options)
    {
        texture.Create();
        texture.Storage(width, height, channels,
                        {options.colorSpace, options.mipmaps ? 0u : 1u, options.mipmaps});
        texture.Update(width, height, channels, pixels, 0, options.colorSpace);
        if (options.mipmaps)
            texture.GenerateMipmaps();

        const auto id = texture.NativeHandle();
        glTextureParameteri(id, GL_TEXTURE_MIN_FILTER, options.mipmaps ? GL_LINEAR_MIPMAP_LINEAR : options.filter);
        glTextureParameteri(id, GL_TEXTURE_MAG_FILTER, options.filter);
        glTextureParameteri(id, GL_TEXTURE_WRAP_S, options.wrapS);
        glTextureParameteri(id, GL_TEXTURE_WRAP_T, options.wrapT);
    }

    inline void UploadTexture(Render::OpenGL::Texture2D& texture, const Imaging::ImageData& image,
                              TextureOptions options = {})
    {
        assert(image.layers == 1 && image.Valid());
        UploadTexture(texture, image.width, image.height, image.channels, image.pixels.data(), options);
    }

    [[nodiscard]] inline bool LoadMaterialMap(Render::OpenGL::Texture2D& texture,
                                              const Sandbox::MaterialMap& map)
    {
        auto image = Assets::LoadImage(map.path);
        if (!image)
        {
            LogError("{}", image.error());
            return false;
        }
        const auto space = map.srgb ? Render::TextureColorSpace::SRGB : Render::TextureColorSpace::Linear;
        UploadTexture(texture, image->width, image->height, image->channels, image->pixels.get(),
                      {.colorSpace = space, .mipmaps = true});
        return true;
    }

    inline void UploadCubemap(Render::OpenGL::TextureCubemap& texture, const Imaging::ImageData& image)
    {
        assert(image.layers == 6 && image.width == image.height && image.channels == 4 && image.Valid());
        texture.Create();
        const auto id = texture.NativeHandle();
        glTextureStorage2D(id, 1, GL_RGBA8, image.width, image.height);
        glTextureSubImage3D(id, 0, 0, 0, 0, image.width, image.height, image.layers,
                            GL_RGBA, GL_UNSIGNED_BYTE, image.pixels.data());
        glTextureParameteri(id, GL_TEXTURE_BASE_LEVEL, 0);
        glTextureParameteri(id, GL_TEXTURE_MAX_LEVEL, 0);
        glTextureParameteri(id, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTextureParameteri(id, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTextureParameteri(id, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTextureParameteri(id, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTextureParameteri(id, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    }

    [[nodiscard]] inline bool LoadCubemap(Render::OpenGL::TextureCubemap& texture,
                                          const Assets::CubemapPaths& paths)
    {
        auto cube = Assets::LoadCubemap(paths);
        if (!cube)
        {
            LogError("{}", cube.error());
            return false;
        }
        UploadCubemap(texture, *cube);
        return true;
    }
} // namespace Eugenix::Tutorial
