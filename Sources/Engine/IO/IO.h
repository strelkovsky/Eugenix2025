#pragma once

//#include <expected>

#include <cassert>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <vector>

// TODO : move to .cpp
namespace
{
    inline std::vector<char> ReadFile(const std::filesystem::path& path,
        std::ios::openmode mode,
        bool addNullTerminator)
    {
        std::ifstream stream(path, std::ios::in | std::ios::ate | std::ios::binary | mode);
        if (!stream.is_open())
            throw std::runtime_error("Failed to open file: " + path.string());

        const std::streamsize size = stream.tellg();
        if (size < 0)
            throw std::runtime_error("Failed to get file size: " + path.string());

        const std::size_t extra = addNullTerminator ? 1u : 0u;
        std::vector<char> data(static_cast<std::size_t>(size) + extra);

        stream.seekg(0, std::ios::beg);
        if (!stream)
            throw std::runtime_error("Failed to seek file: " + path.string());

        if (size > 0)
        {
            if (!stream.read(data.data(), size))
                throw std::runtime_error("Failed to read file: " + path.string());
        }

        if (addNullTerminator)
            data[static_cast<std::size_t>(size)] = '\0';

        return data;
    }
}

namespace Eugenix::IO
{
    struct File
    {
        File() = delete;

        static std::vector<char> ReadText(const std::filesystem::path& path, std::ios::openmode mode = {})
        {
            return ReadFile(path, mode, /*addNullTerminator=*/true);
        }

        static std::vector<char> ReadBinary(const std::filesystem::path& path, std::ios::openmode mode = {})
        {
            return ReadFile(path, mode | std::ios::binary, /*addNullTerminator=*/false);
        }
    };
} // namespace Eugenix::IO
