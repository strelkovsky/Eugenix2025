#pragma once

#include "Image.h"
#include "Core/Log.h"
#include <string_view>

namespace Eugenix::Assets
{
    class ImageLoader
    {
    public:
        ImageData Load(std::string_view name) const
        {
            auto image = LoadImage(name);
            if (!image)
            {
                LogError("{}", image.error());
                return {};
            }
            return std::move(*image);
        }
    };
} // namespace Eugenix::Assets
