#pragma once

#include <algorithm>
#include <cassert>
#include <cmath>
#include <filesystem>
#include <stdexcept>

#include <glad/glad.h>

#include "Assets/ImageLoader.h"
#include "Render/OpenGL/Texture2D.h"

namespace Eugenix::Tutorial
{
    inline void LoadMaterialTexture(
        Render::OpenGL::Texture2D& texture,
        const std::filesystem::path& path,
        Render::TextureColorSpace colorSpace)
    {
        if (texture.NativeHandle())
        {
            throw std::logic_error("Material texture has already been created");
        }

        Assets::ImageLoader loader;
        const auto image = loader.Load(path.string());
        if (!image.pixels)
        {
            throw std::runtime_error("Failed to load material texture: " + path.string());
        }

        texture.Create();
        try
        {
            texture.Upload(image, { .colorSpace = colorSpace });
        }
        catch (...)
        {
            texture.Destroy();
            throw;
        }

        const auto handle = texture.NativeHandle();
        glTextureParameteri(handle, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTextureParameteri(handle, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTextureParameteri(handle, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTextureParameteri(handle, GL_TEXTURE_WRAP_T, GL_REPEAT);
    }
}
