#pragma once

#include <expected>
#include <string>
#include <utility>
#include <vulkan/vulkan.h>

namespace Eugenix::Vulkan
{
    enum class ErrorKind { Vulkan, Asset, Unsupported, InvalidState, Initialization };

    struct Error
    {
        ErrorKind kind;
        std::string message;
        VkResult result = VK_SUCCESS;
    };

    using Status = std::expected<void, Error>;

    template<class T>
    using Result = std::expected<T, Error>;

    inline std::unexpected<Error> fail(ErrorKind kind, std::string message, VkResult result = VK_SUCCESS)
    {
        return std::unexpected(Error{kind, std::move(message), result});
    }

    [[nodiscard]] inline Status checkResult(VkResult result, const char* operation)
    {
        if (result != VK_SUCCESS)
            return fail(ErrorKind::Vulkan, operation, result);
        return {};
    }
}

// Evaluate once and propagate the first failure to the application boundary.
#define EX_TRY(...) \
    do { \
        auto exStatus = (__VA_ARGS__); \
        if (!exStatus) return std::unexpected(std::move(exStatus.error())); \
    } while (false)

#define EX_ASSIGN(destination, ...) \
    do { \
        auto exValue = (__VA_ARGS__); \
        if (!exValue) return std::unexpected(std::move(exValue.error())); \
        (destination) = std::move(*exValue); \
    } while (false)
