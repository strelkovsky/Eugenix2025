#pragma once

#include <cstdint>
#include <optional>

namespace Eugenix::Render
{
    struct BindCount
    {
        uint32_t issued{}, skipped{};
    };

    struct BindingStats
    {
        bool enabled = true;
        BindCount pipeline, vertex, index;
    };

    // An unknown binding is distinct from a known zero handle (e.g. OpenGL unbind).
    template <class Key> class BindingCache
    {
      public:
        [[nodiscard]] constexpr bool Update(Key next, bool enabled, BindCount& count)
        {
            if (enabled && _current == next)
            {
                ++count.skipped;
                return false;
            }
            _current = next;
            ++count.issued;
            return true;
        }

      private:
        std::optional<Key> _current;
    };
} // namespace Eugenix::Render
