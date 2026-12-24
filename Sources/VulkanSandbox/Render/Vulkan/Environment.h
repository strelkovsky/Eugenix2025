#pragma once

#include <cstdlib>
#include <string>

namespace Eugenix::Vulkan
{
    inline std::wstring environmentVariable(const wchar_t* name)
    {
        wchar_t* value{};
        size_t length{};
        if (_wdupenv_s(&value, &length, name) || !value)
            return {};
        std::wstring result(value);
        std::free(value);
        return result;
    }
} // namespace Eugenix::Vulkan
