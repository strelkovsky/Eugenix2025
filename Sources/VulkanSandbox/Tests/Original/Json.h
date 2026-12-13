#pragma once

#include "../Tutorials/RasterLesson.h"
#include <json11/json11.hpp>
#include <fstream>

namespace Eugenix::Vulkan::Tutorial::Original
{
    inline Result<json11::Json> readConfig(const fs::path& path)
    {
        std::ifstream input(path, std::ios::binary);
        if (!input)
            return fail(ErrorKind::Asset, "Cannot open " + path.string());
        std::string text(std::istreambuf_iterator<char>(input), {});
        std::string reason;
        auto config = json11::Json::parse(text, reason);
        if (!reason.empty() || !config.is_object())
            return fail(ErrorKind::Asset, "Invalid config " + path.string() + ": " + reason);
        return config;
    }
} // namespace Eugenix::Vulkan::Tutorial::Original
