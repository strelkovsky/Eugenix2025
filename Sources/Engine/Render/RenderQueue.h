#pragma once

#include "RenderSortKey.h"

#include <algorithm>
#include <ranges>
#include <vector>

namespace Eugenix::Render
{
    // One queue per camera and pass. Only keys move during sorting.
    class RenderQueue
    {
      public:
        void Begin(glm::vec3 eye, std::size_t expectedCount = 0)
        {
            _eye = eye;
            _items.clear();
            _keys.clear();
            _items.reserve(expectedCount);
            _keys.reserve(expectedCount);
        }

        void Submit(const RenderItem& item, glm::vec3 sortOrigin)
        {
            _keys.push_back(RenderSortKey::Make(item, _eye, sortOrigin, _items.size()));
            _items.push_back(item);
        }

        void Submit(const RenderItem& item)
        {
            Submit(item, glm::vec3(item.model[3]));
        }

        // Consume this view before modifying or sorting the queue again.
        [[nodiscard]] auto Sorted(TransparentOrder order = TransparentOrder::BackToFront) &
        {
            std::sort(_keys.begin(), _keys.end(),
                      [order](const auto& a, const auto& b) { return a.Before(b, order); });

            return _keys | std::views::transform([this](const RenderSortKey& key) -> const RenderItem&
                                                 { return _items[key.index]; });
        }

      private:
        glm::vec3 _eye{};
        std::vector<RenderItem> _items;
        std::vector<RenderSortKey> _keys;
    };
} // namespace Eugenix::Render
