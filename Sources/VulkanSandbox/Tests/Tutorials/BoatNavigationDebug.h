#pragma once

#include "BoatTraffic.h"
#include "BoatTrajectory.h"
#include <imgui.h>

namespace Eugenix::Vulkan::Tutorial
{
    struct BoatNavigationDebug
    {
        bool enabled{}, fleet = true, zones = true, deviations = true;
        struct Track
        {
            BoatTrajectory trace;
            unsigned plan{};
            float limit{}, plannedPeak{};
            bool seen{}, finished{};
        };
        std::map<size_t, Track> tracks;
        int selected = -1;

        void begin(const Buoyancy::Settings& helm)
        {
            if (!tracks.empty() && (!enabled || !helm.enabled || selected != helm.boat))
                tracks.clear();
            selected = helm.boat;
            for (auto& [id, track] : tracks)
                track.seen = false;
        }

        void observe(const Buoyancy& motion, const BoatNavigation& player, const BoatAutopilot& pilot,
                     const BoatTraffic& traffic)
        {
            const auto record = [&](size_t id, const BoatNavigation& nav, BoatAutopilot::Mode mode)
            {
                if (id >= motion.bodies.size())
                    return;
                const auto& hull = motion.bodies[id];
                if (!hull.wet || !hull.visible)
                    return;
                auto& track = tracks[id];
                track.seen = true;
                // Keep the last planned leg visible after arrival. A new
                // destination or a switch to manual starts a fresh trace.
                if ((mode == BoatAutopilot::Arrived || mode == BoatAutopilot::Docked) && track.plan)
                {
                    if (!track.finished)
                        track.trace.observe(hull.footprint().center);
                    track.finished = true;
                    return;
                }
                const unsigned plan = nav.hasPlan() ? nav.plans : mode == BoatAutopilot::Braking ? track.plan : 0;
                if (plan != track.plan || track.finished)
                {
                    track = {.plan = plan, .limit = nav.sailing.minimum,
                             .plannedPeak = nav.sailing.peakCurvature, .seen = true};
                    auto& points = track.trace.plan;
                    if (!nav.hybrid.samples.empty())
                    {
                        for (const auto& sample : nav.hybrid.samples)
                            points.push_back(sample.pose.center);
                    }
                    else if (plan)
                    {
                        points.push_back(nav.origin);
                        points.insert(points.end(), nav.bends.begin(), nav.bends.end());
                        points.push_back(nav.destination());
                    }
                }
                track.trace.observe(hull.footprint().center);
            };
            record(size_t(selected), player, pilot.mode);
            if (fleet)
                for (const auto& agent : traffic.agents)
                    if (agent.index != size_t(selected))
                        record(agent.index, agent.navigation, agent.pilot.mode);
        }

        void finish()
        {
            std::erase_if(tracks, [](const auto& entry) { return !entry.second.seen; });
            for (auto& [id, track] : tracks)
                track.trace.measure();
        }

        void report() const
        {
            for (const auto& [id, track] : tracks)
            {
                const auto& t = track.trace;
                std::printf("glTF trajectory | hull %zu | plan %u | points %zu | trail %zu | samples %u | "
                            "error %.6f | rms %.6f | max %.6f | limit %.5f | planned %.5f | actual %.5f | tightest %.5f\n",
                            id + 1, track.plan, t.plan.size(), t.trail.size(), t.samples, t.error, t.rms(), t.peak,
                            track.limit, t.radius(track.plannedPeak), t.radius(t.curvature), t.radius(t.peakCurvature));
            }
        }

        void controls()
        {
            ImGui::Checkbox("Navigation debug", &enabled);
            if (!enabled)
                return;
            ImGui::Checkbox("AI trajectories", &fleet);
            ImGui::SameLine();
            ImGui::Checkbox("Junction zones", &zones);
            ImGui::SameLine();
            ImGui::Checkbox("Deviations", &deviations);
            if (ImGui::Button("Clear traces"))
                tracks.clear();
            ImGui::TextDisabled("Current leg in U. Zero radius means straight or insufficient samples.");
            for (const auto& [id, track] : tracks)
            {
                const auto& t = track.trace;
                ImGui::Text("#%zu  Samples %u  Error %.4f  RMS %.4f  Max %.4f", id + 1, t.samples, t.error, t.rms(), t.peak);
                ImGui::TextDisabled("R limit %.3f  Plan min %.3f  Actual %.3f  Min %.3f", track.limit,
                                    t.radius(track.plannedPeak), t.radius(t.curvature), t.radius(t.peakCurvature));
            }
        }

        void draw(const mat4& vp, float level, const BoatReservations& junctions) const
        {
            const auto size = ImGui::GetIO().DisplaySize;
            if (tracks.empty() || size.x <= 0.f || size.y <= 0.f)
                return;
            auto& canvas = *ImGui::GetBackgroundDrawList();
            constexpr auto ink = IM_COL32(6, 18, 30, 222), white = IM_COL32(235, 248, 255, 255);
            constexpr auto cyan = IM_COL32(69, 228, 255, 255), amber = IM_COL32(255, 196, 63, 255);
            constexpr auto red = IM_COL32(255, 99, 104, 255), green = IM_COL32(100, 244, 162, 255);
            const auto clip = [&](vec2 p) { return vp * vec4(p.x, level, p.y, 1.f); };
            const auto pixel = [&](vec4 p)
            {
                return ImVec2((1.f + p.x / p.w) * size.x * .5f, (1.f - p.y / p.w) * size.y * .5f);
            };
            const auto line = [&](vec2 from, vec2 to, ImU32 color, float width)
            {
                auto a = clip(from), b = clip(to);
                // Clip in the stable OpenGL frustum before dividing by w.
                // A chase camera frequently straddles the recorded trail.
                for (int axis = 0; axis < 3; ++axis)
                    for (float sign : {-1.f, 1.f})
                    {
                        const float x = a.w + sign * a[axis], y = b.w + sign * b[axis];
                        if (x < 0.f && y < 0.f)
                            return;
                        if (x < 0.f)
                            a = mix(a, b, x / (x - y));
                        else if (y < 0.f)
                            b = mix(b, a, y / (y - x));
                    }
                if (a.w <= 0.f || b.w <= 0.f)
                    return;
                canvas.AddLine(pixel(a), pixel(b), ink, width + 2.f);
                canvas.AddLine(pixel(a), pixel(b), color, width);
            };

            if (zones)
                for (const auto& zone : junctions.zones)
                {
                    const auto tint = zone.line.size() > zone.grants.size() ? red : green;
                    vec2 previous = zone.center + vec2(zone.radius, 0.f);
                    for (int i = 1; i <= 48; ++i)
                    {
                        const float a = radians(i * 7.5f);
                        const vec2 p = zone.center + zone.radius * vec2(std::cos(a), std::sin(a));
                        if (i % 2)
                            line(previous, p, tint, 2.f);
                        previous = p;
                    }
                }

            char text[96];
            for (const auto& [id, track] : tracks)
            {
                const auto& t = track.trace;
                for (size_t i = 1; i < t.plan.size(); ++i)
                    line(t.plan[i - 1], t.plan[i], cyan, 2.5f);
                for (size_t i = 1; i < t.trail.size(); ++i)
                    line(t.trail[i - 1], t.trail[i], amber, 2.f);
                line(t.trail.back(), t.tip, amber, 2.f);
                if (deviations && t.error > .001f)
                    line(t.tip, t.nearest, white, 2.f);
                if (deviations && t.peak > .001f)
                    line(t.worst, t.reference, red, 3.f);

                const vec4 p = clip(t.tip);
                if (p.w <= 0.f || any(greaterThan(abs(vec3(p)), vec3(p.w))))
                    continue;
                const auto status = junctions.status(id);
                const auto tint = status.approaching ? amber : status.waiting() ? red : status.rank == 0 ? green : white;
                const auto pos = pixel(p);
                canvas.AddCircleFilled(pos, 5.f, ink);
                canvas.AddCircleFilled(pos, 3.f, tint);
                if (track.finished)
                    std::snprintf(text, sizeof(text), "%02zu  END", id + 1);
                else if (status.recovering && status.rank >= 0)
                    std::snprintf(text, sizeof(text), "%02zu  %s", id + 1, status.waiting() ? "YIELD" : "PASS");
                else if (status.deferred)
                    std::snprintf(text, sizeof(text), "%02zu  DEFER", id + 1);
                else if (status.reserved && !status.waiting())
                    std::snprintf(text, sizeof(text), "%02zu  NEXT", id + 1);
                else if (status.localOnly && status.rank == 0)
                    std::snprintf(text, sizeof(text), "%02zu  LOCAL", id + 1);
                else if (status.speedLimit > 0.f)
                    std::snprintf(text, sizeof(text), "%02zu  CAP %.2f", id + 1, status.speedLimit);
                else if (status.approaching)
                    std::snprintf(text, sizeof(text), "%02zu  ETA %.1f", id + 1, status.entry);
                else if (status.waiting())
                    std::snprintf(text, sizeof(text), "%02zu  WAIT %d", id + 1, status.rank);
                else if (status.rank < 0 && status.departure.active())
                    std::snprintf(text, sizeof(text), "%02zu  EXIT", id + 1);
                else
                    std::snprintf(text, sizeof(text), "%02zu%s", id + 1, status.rank == 0 ? "  GO" : "");
                const float x = pos.x + 9.f, y = pos.y - 26.f;
                canvas.AddRectFilled({x, y}, {x + ImGui::CalcTextSize(text).x + 12.f, y + 21.f}, ink, 4.f);
                canvas.AddText({x + 6.f, y + 3.f}, tint, text);
            }

            const float x = std::max(0.f, size.x - 292.f);
            float y = 16.f;
            canvas.AddRectFilled({x, y}, {size.x - 16.f, y + 64.f + 19.f * tracks.size()}, ink, 7.f);
            canvas.AddText({x + 12, y + 9}, cyan, "PLAN");
            canvas.AddText({x + 70, y + 9}, amber, "TRAIL");
            if (deviations)
                canvas.AddText({x + 135, y + 9}, red, "MAX ERROR");
            canvas.AddText({x + 12, y + 33}, white, "ID    RMS     MAX     R PLAN   R MIN");
            for (const auto& [id, track] : tracks)
            {
                const auto& t = track.trace;
                y += 19.f;
                const auto color = id == size_t(selected) ? amber : white;
                std::snprintf(text, sizeof(text), "%02zu", id + 1);
                canvas.AddText({x + 12, y + 33}, color, text);
                const auto column = [&](float offset, float value, bool valid, ImU32 tint)
                {
                    std::snprintf(text, sizeof(text), "%.3f", value);
                    canvas.AddText({x + offset, y + 33}, tint, valid ? text : "  -");
                };
                const float planned = t.radius(track.plannedPeak), actual = t.radius(t.peakCurvature);
                column(47, t.rms(), t.samples != 0, color);
                column(103, t.peak, t.samples != 0, color);
                column(159, planned, planned > 0.f, color);
                column(222, actual, actual > 0.f, actual > 0.f && actual < track.limit ? red : color);
            }
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
