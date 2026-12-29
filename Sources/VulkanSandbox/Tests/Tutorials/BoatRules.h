#pragma once

#include "BoatDrive.h"
#include <cstdio>
#include <vector>

namespace Eugenix::Vulkan::Tutorial
{
    // Simplified Rules 13-17 for powered boats in sight of one another.
    // The thresholds and horizon below are simulation tuning, not legal limits.
    struct BoatRules
    {
        using vec2 = glm::vec2;
        struct Vessel
        {
            Hulls::Box box;
            vec2 speed;
            float yaw;
            enum Motion { Drifting, Powered, Moored } motion = Drifting;
            size_t id{};
            float launch{}; // Known forward intent before the first physics step.

            vec2 bow() const { return -Hulls::perpendicular(box.right); }
            vec2 velocity(vec2 flow) const
            {
                return launch > 0.f && length(speed - flow) < .02f ? flow + launch * bow() : speed;
            }
        };

        enum Role { Clear, HeadOn, GiveWay, StandOn, Overtaking, Overtaken };
        struct Encounter
        {
            size_t id{};
            Role role{};
            float time{}, distance{};
            bool hold() const { return role == StandOn || role == Overtaken; }
        };

        bool enabled{};
        Encounter focus;
        bool emergency{};
        unsigned meetings{}, yields{}, holds{}, passes{}, overtaken{}, overrides{}, starboard{};
        std::vector<Encounter> pairs;

        const char* label() const
        {
            if (emergency)
                return "EMERGENCY";
            switch (focus.role)
            {
            case HeadOn: return "HEAD ON";
            case GiveWay: return "GIVE WAY";
            case StandOn: return "STAND ON";
            case Overtaking: return "OVERTAKE";
            case Overtaken: return "OVERTAKEN";
            default: return "";
            }
        }

        void reset()
        {
            focus = {};
            emergency = false;
            pairs.clear();
        }

        static Encounter assess(const Vessel& own, const Vessel& other, vec2 flow, float horizon, Role prior)
        {
            Encounter result{other.id};
            if (own.motion != Vessel::Powered || other.motion != Vessel::Powered)
                return result;

            const vec2 separation = other.box.center - own.box.center;
            const float range = length(separation);
            if (range < 1e-5f)
                return result;
            const vec2 a = own.velocity(flow), b = other.velocity(flow);
            const vec2 relative = b - a;
            const float closing = -dot(separation, relative);
            result.time = closing / std::max(dot(relative, relative), 1e-7f);
            result.distance = length(separation + relative * std::clamp(result.time, 0.f, horizon));
            const float margin = length(own.box.half) + length(other.box.half) + .05f;
            const bool risk = closing > 0.f && result.time <= horizon && result.distance < margin;

            // Rule 13(d). Do not reclassify the pair at the beam. Retain the
            // obligation until longitudinally clear or well separated again.
            if (prior == Overtaking || prior == Overtaken)
            {
                const float along = prior == Overtaking ? -dot(separation, other.bow()) : dot(separation, own.bow());
                if (risk || (along < margin && (range < 2.5f * margin || closing > 0.f)))
                    result.role = prior;
                return result;
            }
            if (prior != Clear && closing > 0.f && range < 3.f * margin)
            {
                result.role = prior;
                return result;
            }
            if (!risk || dot(a - flow, own.bow()) < .015f || dot(b - flow, other.bow()) < .015f)
                return result;

            const vec2 bearing = separation / range;
            constexpr float stern = .38268343f; // sin(22.5 degrees)
            const float ahead = dot(bearing, own.bow());
            const float opposite = -dot(bearing, other.bow());
            if (prior != Clear)
                result.role = prior;
            else if (opposite < -stern && dot(a - b, other.bow()) > 0.f)
                result.role = Overtaking;
            else if (ahead < -stern && dot(b - a, own.bow()) > 0.f)
                result.role = Overtaken;
            else if (ahead > .9659f && opposite > .9659f && dot(own.bow(), other.bow()) < -.94f)
                result.role = HeadOn;
            else
            {
                // In adjacent lanes the hulls can pass port to port even
                // inside the conservative CPA margin. A crossing ahead
                // requires opposite bearing sides for the two vessels.
                const bool onRight = dot(bearing, own.box.right) > 0.f;
                const bool otherRight = dot(-bearing, other.box.right) > 0.f;
                if (onRight != otherRight)
                    result.role = onRight ? GiveWay : StandOn;
            }
            return result;
        }

        void update(const Vessel& own, const std::vector<Vessel>& others, vec2 flow, float horizon)
        {
            focus = {};
            emergency = false;
            next.clear();
            for (const auto& other : others)
            {
                Role prior = Clear;
                for (const auto& pair : pairs)
                    if (pair.id == other.id)
                        prior = pair.role;
                auto pair = assess(own, other, flow, horizon, prior);
                if (pair.role != prior)
                {
                    meetings += pair.role == HeadOn;
                    yields += pair.role == GiveWay;
                    holds += pair.role == StandOn;
                    passes += pair.role == Overtaking;
                    overtaken += pair.role == Overtaken;
                }
                next.push_back(pair);
                // A retained overtaking obligation with a past CPA must
                // not mask an approaching vessel in a multi-boat encounter.
                if (pair.role != Clear && (focus.role == Clear ||
                    (pair.time > 0.f && (focus.time <= 0.f || pair.time < focus.time))))
                    focus = pair;
            }
            pairs.swap(next);
        }

        void report(size_t index) const
        {
            if (enabled)
                std::printf("glTF COLREGs | hull %zu | head %u | starboard %u | give %u | hold %u | pass %u | "
                            "overtaken %u | emergency %u\n", index + 1, meetings, starboard, yields, holds,
                            passes, overtaken, overrides);
        }

      private:
        std::vector<Encounter> next;
    };
} // namespace Eugenix::Vulkan::Tutorial
