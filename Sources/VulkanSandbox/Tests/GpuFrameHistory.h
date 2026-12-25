#pragma once

#include <algorithm>
#include <cstddef>
#include <deque>
#include <map>
#include <optional>
#include <string_view>
#include <tuple>
#include <vector>

namespace Eugenix::Vulkan::Timeline
{
    struct Distribution
    {
        size_t samples{}, median{}, peak{};
        double p50{}, p95{}, maximum{};

        bool spike(double ms) const
        {
            return samples >= 5 && p50 > 0 && ms > 1.5 * p50;
        }
    };

    // The newest entry follows the completed GPU submission, not the current CPU frame.
    // Pinning copies a single value snapshot so the reference can outlive ring eviction.
    template <class Frame> class History
    {
      public:
        static constexpr size_t capacity = 120;

        void push(Frame&& frame)
        {
            if (_paused)
                return;
            if (_frames.size() == capacity)
                _frames.pop_front();
            _frames.push_back(std::move(frame));
            _index = _frames.size() - 1;
            updateDistribution();
        }

        void clear()
        {
            _frames.clear();
            _reference.reset();
            _stats = {};
            _index = 0;
            _paused = false;
        }

        const auto& frames() const { return _frames; }
        const Distribution& stats() const { return _stats; }
        size_t index() const { return _index; }
        const Frame& selected() const { return _frames[_index]; }
        bool paused() const { return _paused; }
        bool pinned() const { return _reference.has_value(); }

        void select(size_t index)
        {
            if (index < _frames.size())
            {
                _index = index;
                _paused = true;
            }
        }

        void resume()
        {
            _paused = false;
            if (!_frames.empty())
                _index = _frames.size() - 1;
        }

        void pin(size_t index)
        {
            if (index < _frames.size())
                _reference = _frames[index];
        }

        void automatic() { _reference.reset(); }

        const Frame* reference() const
        {
            if (_reference)
                return &*_reference;
            return _stats.samples ? &_frames[_stats.median] : nullptr;
        }

      private:
        std::deque<Frame> _frames;
        std::optional<Frame> _reference;
        Distribution _stats;
        size_t _index{};
        bool _paused{};

        void updateDistribution()
        {
            std::vector<std::pair<double, size_t>> sorted;
            sorted.reserve(_frames.size());
            for (size_t i = 0; i < _frames.size(); ++i)
                if (auto ms = _frames[i].gpuMs)
                    sorted.emplace_back(*ms, i);

            _stats = {};
            if (sorted.empty())
                return;
            std::ranges::sort(sorted);
            // Nearest rank keeps P50 attached to a real frame, also for an even sample count.
            const size_t count = sorted.size();
            const auto [median, index] = sorted[(count - 1) / 2];
            _stats = {count, index, sorted.back().second, median,
                      sorted[(95 * count - 1) / 100].first, sorted.back().first};
        }
    };

    struct Comparison
    {
        std::vector<std::optional<size_t>> matches;
        std::vector<size_t> removed;
    };

    // Repeated shaders are paired in occurrence order within one stage, name and subresource.
    // Inserting an unrelated pass does not shift the rest of the comparison.
    template <class Rows> Comparison compare(const Rows& current, const Rows& reference)
    {
        using Key = std::tuple<bool, std::string_view, std::string_view>;
        auto key = [](const auto& row) -> Key { return {row.groups.width != 0, row.name, row.suffix}; };
        std::map<Key, std::vector<size_t>> positions;
        for (size_t i = reference.size(); i > 0; --i)
            positions[key(reference[i - 1])].push_back(i - 1);

        Comparison result;
        result.matches.resize(current.size());
        for (size_t i = 0; i < current.size(); ++i)
        {
            auto found = positions.find(key(current[i]));
            if (found == positions.end() || found->second.empty())
                continue;
            result.matches[i] = found->second.back();
            found->second.pop_back();
        }
        for (const auto& [id, indices] : positions)
            result.removed.insert(result.removed.end(), indices.begin(), indices.end());
        std::ranges::sort(result.removed);
        return result;
    }
} // namespace Eugenix::Vulkan::Timeline
