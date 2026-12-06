#pragma once

#include <cmath>

#include <glad/glad.h>

#include "CubemapDirection.h"
#include "ProceduralImage.h"
#include "Render/OpenGL/Texture2D.h"
#include "Render/OpenGL/TextureCubemap.h"

namespace Eugenix::Tutorial
{
    inline void CreateDeferredCheckerTexture(Render::OpenGL::Texture2D& texture)
    {
        const auto image = MakeCheckerImage(64, 8, { 105, 105, 105, 255 }, { 215, 215, 215, 255 });
        texture.Create();
        texture.Upload(image, {
            .colorSpace = Render::TextureColorSpace::Linear,
            .mipLevels = 1,
            .generateMipmaps = false
        });
        glTextureParameteri(texture.NativeHandle(), GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTextureParameteri(texture.NativeHandle(), GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    }

    template<class SampleDirection>
    auto MakeCubemapFaces(int size, SampleDirection sample)
    {
        std::array<Assets::ImageData, 6> faces;
        for (int face = 0; face < 6; ++face)
        {
            faces[face] = MakeRgbaImage(size, size, [&](int x, int y) {
                const float s = 2.0f * (float(x) + 0.5f) / size - 1.0f;
                const float t = 2.0f * (float(y) + 0.5f) / size - 1.0f;
                return OpaqueRgb8(sample(FaceDirection(face, s, t)));
            });
        }
        return faces;
    }

    inline void CreateLinearCubemap(
        Render::OpenGL::TextureCubemap& texture,
        const std::array<Assets::ImageData, 6>& faces)
    {
        texture.Create();
        texture.Storage(faces);
        texture.Update(faces);
        const auto handle = texture.NativeHandle();
        glTextureParameteri(handle, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTextureParameteri(handle, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTextureParameteri(handle, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTextureParameteri(handle, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTextureParameteri(handle, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    }
}
