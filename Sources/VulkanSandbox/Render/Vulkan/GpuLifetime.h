#pragma once

#include <algorithm>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <utility>

namespace Eugenix::Vulkan
{
    // One graphics queue on the recording thread. Serial zero means no submission yet.
    // Only FrameSubmission advances the timeline, using successful submits and observed fences.
    class GpuLifetime
    {
      public:
        struct Stats
        {
            uint64_t submitted{}, completed{};
            uint64_t deferred{}, released{}, peakPending{};
        };

        using Release = std::move_only_function<void() noexcept>;

        GpuLifetime() = default;
        GpuLifetime(const GpuLifetime&) = delete;
        GpuLifetime& operator=(const GpuLifetime&) = delete;

        const Stats& stats() const { return _stats; }
        size_t pending() const { return _pending.size(); }

        // Capture owned handles by value. During recording even a wait for all prior frames
        // cannot retire resources referenced by the commands currently being built.
        void defer(Release release)
        {
            if (!release)
                return;
            const auto serial = _recording ? _recording : _stats.submitted;
            if (serial <= _stats.completed)
            {
                release();
                return;
            }

            _pending.push_back({serial, std::move(release)});
            ++_stats.deferred;
            _stats.peakPending = std::max<uint64_t>(_stats.peakPending, _pending.size());
        }

        template<class T>
        void retire(std::unique_ptr<T> resource)
        {
            if (resource)
                defer([owned = std::move(resource)]() mutable noexcept { owned.reset(); });
        }

      private:
        friend class FrameSubmission;

        struct Entry
        {
            uint64_t serial;
            Release release;
        };

        uint64_t begin() { return _recording = _stats.submitted + 1; }

        uint64_t submitted()
        {
            _stats.submitted = std::exchange(_recording, 0);
            return _stats.submitted;
        }

        void complete(uint64_t serial)
        {
            // A later graphics fence also covers earlier submissions on the same queue.
            _stats.completed = std::max(_stats.completed, serial);
            while (!_pending.empty() && _pending.front().serial <= _stats.completed)
                releaseFront();
        }

        void releaseFront()
        {
            auto release = std::move(_pending.front().release);
            _pending.pop_front();
            ++_stats.released;
            release();
        }

        // The device is drained or lost and command buffers have been discarded. An abandoned
        // recording has no fence and must never be reported as a successful submission.
        void shutdown()
        {
            while (!_pending.empty())
                releaseFront();
            _recording = 0;
            _stats = {};
        }

        uint64_t _recording{};
        Stats _stats;
        std::deque<Entry> _pending;
    };
}
