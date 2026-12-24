#pragma once

#include <chrono>
#include <cstdio>
#include <format>
#include <optional>
#include "CameraTrack.h"

namespace Eugenix::Vulkan::Capture
{
    struct CameraOptions
    {
        std::filesystem::path record, play;
        bool loop{};
        unsigned warmup{};
    };

    class CameraRecorder
    {
        using Clock = std::chrono::steady_clock;
        enum class Mode { Idle, Record, Play };

      public:
        Result<> configure(const CameraOptions& options, std::string_view key,
                           const std::filesystem::path& directory, unsigned fps, bool bounded)
        {
            _key = key;
            _folder = directory / "Cameras" / _key;
            _fps = fps;
            _loop = options.loop;
            _warmup = options.warmup;
            _bounded = bounded;
            _automated = !options.play.empty() || !options.record.empty();
            if (!options.play.empty())
                return play(options.play);
            if (!options.record.empty())
                record(options.record);
            return {};
        }

        bool active() const { return _mode != Mode::Idle; }
        bool playing() const { return _mode == Mode::Play; }
        bool automated() const { return _automated; }
        bool finished() const { return _finished; }

        Result<> beginFrame(bool toggleRecord, bool togglePlay)
        {
            if (!_automated && (toggleRecord || togglePlay))
            {
                if (active())
                    return stop();
                if (toggleRecord)
                {
                    const auto now = std::chrono::floor<std::chrono::milliseconds>(std::chrono::system_clock::now());
                    record(_folder / std::format("{:%Y%m%d-%H%M%S}.cam", now));
                }
                else
                    EX_TRY(play(latest()));
            }
            if (!active())
                return {};

            _pose.reset();
            const auto now = Clock::now();
            if (!_frame)
                _start = now;
            const auto tick = _frame > _warmup ? _frame - _warmup : 0;
            const double seconds = _automated ? double(tick) / _fps :
                std::chrono::duration<double>(now - _start).count();
            _time = seconds;
            if (_loop)
            {
                const auto period = _track.duration();
                const auto cycle = std::floor(seconds / period);
                if (cycle != _cycle)
                    _previous = -1;
                _cycle = cycle;
                _time = seconds - cycle * period;
            }
            return {};
        }

        // Resolve once, after input but before view matrices, lighting and visibility are computed.
        bool apply(Scene::Camera& camera, bool cut = false, float* focus = nullptr)
        {
            if (!active())
                return cut;
            if (playing())
            {
                _pose = _track.sample(_time, _previous);
                camera.SetPosition(_pose->eye);
                camera.SetAngles(_pose->yaw, _pose->pitch);
                if (focus && _pose->focus > 0)
                    *focus = _pose->focus;
                return _pose->cut;
            }

            _pose = CameraKey{_time, camera.Position(), camera.Yaw(), camera.Pitch(),
                              focus ? *focus : 0.f, cut || !_frame};
            return cut;
        }

        Result<> submitted()
        {
            if (!active())
                return {};
            if (!_pose)
                return fail(ErrorKind::Unsupported, "This sample or mode has no supported camera");
            // Very light samples can run at thousands of FPS. Keep cuts even between regular keys.
            if (!playing() && (_automated || _pose->cut || _time - _track.lastTime() >= 1. / 120))
                EX_TRY(_track.append(*_pose));
            ++_frame;
            _previous = _time;
            if (playing() && !_loop && _frame > _warmup && _time >= _track.lastTime() &&
                (!_automated || !_bounded))
            {
                _finished = _automated;
                return stop();
            }
            return {};
        }

        Result<> stop()
        {
            const auto previous = std::exchange(_mode, Mode::Idle);
            if (previous == Mode::Record)
            {
                EX_TRY(_track.save(_path, _key));
                std::printf("Camera saved | %zu keys | %.3f s | %ls\n", _track.size(), _track.lastTime(),
                            _path.c_str());
            }
            _track = {};
            return {};
        }

        void cancel()
        {
            _mode = Mode::Idle;
            _track = {};
        }

      private:
        void record(const std::filesystem::path& path)
        {
            _path = path;
            _mode = Mode::Record;
            _frame = 0;
            _track = {};
            std::printf("Camera recording | %ls\n", path.c_str());
        }

        Result<> play(const std::filesystem::path& path)
        {
            EX_TRY(_track.load(path, _key));
            _mode = Mode::Play;
            _frame = 0;
            _previous = -1;
            std::printf("Camera playback | %zu keys | %.3f s | %ls\n", _track.size(), _track.lastTime(),
                        path.c_str());
            return {};
        }

        std::filesystem::path latest() const
        {
            std::filesystem::path path;
            std::error_code ec;
            for (std::filesystem::directory_iterator it(_folder, ec), end; !ec && it != end; it.increment(ec))
                if (it->path().extension() == ".cam" && it->is_regular_file(ec) && it->path() > path)
                    path = it->path();
            return path;
        }

        std::filesystem::path _path, _folder;
        std::string _key;
        Mode _mode{};
        CameraTrack _track;
        std::optional<CameraKey> _pose;
        Clock::time_point _start;
        uint64_t _frame{};
        unsigned _fps{}, _warmup{};
        double _time{}, _previous{}, _cycle{};
        bool _automated{}, _bounded{}, _loop{}, _finished{};
    };
} // namespace Eugenix::Vulkan::Capture
