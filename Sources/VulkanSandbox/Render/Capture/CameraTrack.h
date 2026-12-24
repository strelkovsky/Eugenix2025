#pragma once

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <vector>
#include "Engine/Scene/Camera.h"
#include "Render/Vulkan/Result.h"

namespace Eugenix::Vulkan::Capture
{
    struct CameraKey
    {
        double seconds{};
        glm::vec3 eye{};
        float yaw{}, pitch{}, focus{};
        bool cut{};
    };

    class CameraTrack
    {
      public:
        static constexpr size_t limit = 500000;

        Result<> append(CameraKey key)
        {
            if (_keys.size() >= limit || !std::isfinite(key.seconds) || key.seconds > 86400 ||
                (_keys.empty() ? key.seconds != 0 : key.seconds <= _keys.back().seconds) ||
                !glm::all(glm::lessThanEqual(glm::abs(key.eye), glm::vec3(100000))) ||
                !std::isfinite(key.yaw) || std::abs(key.yaw) > 1.e7f ||
                !std::isfinite(key.pitch) || std::abs(key.pitch) > 90 ||
                !std::isfinite(key.focus) || key.focus < 0 || key.focus > 100000)
                return fail(ErrorKind::Asset, "Invalid camera key or recording limit exceeded");

            _keys.push_back(key);
            return {};
        }

        size_t size() const { return _keys.size(); }
        double lastTime() const { return _keys.back().seconds; }

        // Each key owns its display interval, including the final key of a looping clip.
        double duration() const
        {
            return size() == 1 ? 1. / 60 : lastTime() + (lastTime() - _keys[size() - 2].seconds);
        }

        // A cut belongs to the incoming key. Never interpolate towards it from the previous shot.
        CameraKey sample(double time, double previous) const
        {
            const auto next = std::upper_bound(_keys.begin(), _keys.end(), time,
                [](double t, const CameraKey& k) { return t < k.seconds; });
            if (next == _keys.begin())
                return _keys.front();

            auto result = *std::prev(next);
            result.cut = previous < 0 || previous > time;
            for (auto it = next; !result.cut && it != _keys.begin() && std::prev(it)->seconds > previous; --it)
                result.cut = std::prev(it)->cut;

            if (next == _keys.end() || next->cut || time == result.seconds)
                return result;

            const float alpha = float((time - result.seconds) / (next->seconds - result.seconds));
            result.eye = glm::mix(result.eye, next->eye, alpha);
            result.yaw += std::remainder(next->yaw - result.yaw, 360.f) * alpha;
            result.pitch = std::lerp(result.pitch, next->pitch, alpha);
            result.focus = std::lerp(result.focus, next->focus, alpha);
            return result;
        }

        Result<> load(const std::filesystem::path& path, std::string_view sampleId)
        {
            std::ifstream in(path);
            in.imbue(std::locale::classic());
            std::string header, id;
            unsigned version{};
            size_t count{};
            if (!(in >> std::setw(32) >> header >> version >> std::setw(32) >> id >> count) ||
                header != "EugenixCamera" || version != 1 || id != sampleId || !count || count > limit)
                return fail(ErrorKind::Asset, "Missing, incompatible or invalid camera track");

            CameraTrack track;
            for (size_t i = 0; i < count; ++i)
            {
                CameraKey k;
                if (!(in >> k.seconds >> k.eye.x >> k.eye.y >> k.eye.z >> k.yaw >> k.pitch >> k.focus >> k.cut))
                    return fail(ErrorKind::Asset, "Incomplete camera track");
                EX_TRY(track.append(k));
            }
            if (!(in >> std::ws).eof())
                return fail(ErrorKind::Asset, "Unexpected data after camera track");
            _keys.swap(track._keys);
            return {};
        }

        Result<> save(const std::filesystem::path& path, std::string_view sampleId) const
        {
            if (_keys.empty())
                return fail(ErrorKind::InvalidState, "No camera poses recorded");
            std::error_code ec;
            if (path.has_parent_path())
                std::filesystem::create_directories(path.parent_path(), ec);
            if (ec)
                return fail(ErrorKind::Asset, "Cannot create camera directory");

            std::ofstream out(path, std::ios::noreplace);
            if (!out)
                return fail(ErrorKind::Asset, "Cannot create camera track (use a new filename)");
            out.imbue(std::locale::classic());
            out << "EugenixCamera 1 " << sampleId << ' ' << size() << '\n'
                << std::setprecision(std::numeric_limits<double>::max_digits10);
            for (const auto& k : _keys)
                out << k.seconds << ' ' << k.eye.x << ' ' << k.eye.y << ' ' << k.eye.z << ' '
                    << k.yaw << ' ' << k.pitch << ' ' << k.focus << ' ' << k.cut << '\n';
            out.close();
            if (!out)
            {
                std::filesystem::remove(path, ec);
                return fail(ErrorKind::Asset, "Cannot write camera track");
            }
            return {};
        }

      private:
        std::vector<CameraKey> _keys;
    };
} // namespace Eugenix::Vulkan::Capture
