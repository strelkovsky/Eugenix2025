#pragma once

#include "Buoyancy.h"
#include <imgui.h>
#include <cstdio>

namespace Eugenix::Vulkan::Tutorial
{
    // Instruments read the final hull pose, never the chase camera.
    struct BoatDashboard
    {
        enum Mode { Auto, Off, On };
        int mode = Auto;
        bool hideViewer{};
        ImVec2 viewerPos{}, viewerSize{};
        int boat = -1;
        float heading{}, course{}, groundSpeed{}, waterSpeed{}, throttle{}, rudder{}, rpm{}, clearance{};
        bool grounded{}, shallow{}, bank{};

        bool enabled(const Buoyancy::Settings& helm) const
        {
            return mode == On || (mode == Auto && helm.steering);
        }

        static float bearing(vec2 direction)
        {
            // North is world -Z. Positive angles turn towards +X.
            const float angle = glm::degrees(std::atan2(direction.x, -direction.y));
            return angle < 0.f ? angle + 360.f : angle;
        }

        void update(const Buoyancy& motion, const InstancedScene& scene, float dt)
        {
            const auto& helm = motion.settings;
            if (!helm.enabled || scene.groundShading.water.y <= 0.f || size_t(helm.boat) >= motion.bodies.size() ||
                !motion.bodies[helm.boat].visible || !motion.bodies[helm.boat].wet)
            {
                boat = -1;
                return;
            }

            const auto& hull = motion.bodies[helm.boat];
            const vec2 bow = -Hulls::perpendicular(hull.footprint().right);
            heading = bearing(bow);
            groundSpeed = length(hull.speed);
            course = groundSpeed > .001f ? bearing(hull.speed) : -1.f;
            waterSpeed = dot(hull.speed - scene.interaction.current, bow);
            clearance = std::max(0.f, hull.state.x - hull.floorHeight);
            grounded = hull.depthKnown && (hull.keel <= hull.floorHeight || clearance == 0.f);
            if (!hull.depthKnown)
                clearance = -1.f;
            shallow = clearance >= 0.f && clearance < .025f;
            bank = hull.blocked;
            throttle = helm.steering ? motion.throttle() : 0.f;
            rudder = helm.steering ? motion.rudder() : 0.f;

            // There is no shaft simulation. Approximate the tachometer only,
            // without feeding the indicated RPM back into the thrust model.
            const float idle = helm.steering ? 750.f : 0.f;
            if (boat != helm.boat)
                rpm = idle;
            boat = helm.boat;
            const float target = idle + 5250.f * std::abs(throttle);
            rpm += (target - rpm) * -std::expm1(-(target > rpm ? 5.f : 3.f) * dt);
        }

        void report() const
        {
            if (boat >= 0)
                std::printf("glTF dashboard | boat %d | heading %.4f | course %.4f | speed %.6f | surge %.6f | "
                            "rpm %.2f | throttle %.3f | rudder %.3f | clearance %.6f | grounded %d | shallow %d | bank %d\n",
                            boat + 1, heading, course, groundSpeed, waterSpeed, rpm, throttle, rudder, clearance,
                            int(grounded), int(shallow), int(bank));
        }

        void draw(const char* pilot) const
        {
            if (boat < 0)
                return;
            const auto size = ImGui::GetIO().DisplaySize;
            if (size.x <= 0.f || size.y <= 0.f)
                return;

            auto& canvas = *ImGui::GetBackgroundDrawList();
            const float base = std::min({size.x / 658.f, size.y / 440.f, std::clamp(size.y / 900.f, 1.f, 1.65f)});
            float scale = base, mid = size.x * .5f, top{};
            // Leave each instrument centred unless the viewer covers it.
            const auto place = [&](float halfWidth, float height, float margin, bool bottom)
            {
                float left = 0.f, right = size.x;
                const float y = bottom ? size.y - (height + margin) * base : margin * base;
                if (viewerSize.x > 0.f && viewerPos.y < y + height * base && viewerPos.y + viewerSize.y > y)
                {
                    if (viewerPos.x < size.x - viewerPos.x - viewerSize.x)
                        left = viewerPos.x + viewerSize.x;
                    else
                        right = viewerPos.x;
                }
                const float span = 2.f * (halfWidth + 12.f);
                scale = std::min(base, std::max(.65f, (right - left) / span));
                const float inset = span * scale * .5f;
                mid = left + inset <= right - inset ? std::clamp(size.x * .5f, left + inset, right - inset)
                                                 : size.x * .5f;
                top = bottom ? size.y - (height + margin) * scale : margin * scale;
            };
            const auto point = [&](float x, float y) { return ImVec2(mid + x * scale, top + y * scale); };
            const auto line = [&](float x, float y, float x2, float y2, ImU32 color, float width = 1.f)
            {
                canvas.AddLine(point(x, y), point(x2, y2), color, width * scale);
            };
            const auto label = [&](float x, float y, ImU32 color, const char* text, float zoom = 1.f)
            {
                auto* font = ImGui::GetFont();
                const float pixels = 13.f * scale * zoom;
                const auto bounds = font->CalcTextSizeA(pixels, FLT_MAX, 0.f, text);
                const auto center = point(x, y);
                canvas.AddText(font, pixels, {std::round(center.x - bounds.x * .5f),
                                              std::round(center.y - bounds.y * .5f)}, color, text);
            };

            constexpr ImU32 panel = IM_COL32(4, 17, 29, 241), track = IM_COL32(56, 83, 98, 255);
            constexpr ImU32 white = IM_COL32(246, 251, 255, 255), muted = IM_COL32(168, 201, 213, 255);
            constexpr ImU32 sea = IM_COL32(83, 239, 218, 255), amber = IM_COL32(255, 193, 95, 255);
            constexpr ImU32 danger = IM_COL32(255, 109, 91, 255);
            char text[48];

            // Continuous compass tape. Wrap labels, not the tick positions.
            place(216, 66, 18, false);
            canvas.AddRectFilled(point(-216, 0), point(216, 66), panel, 12 * scale);
            constexpr const char* directions[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
            const int tick = int(heading / 5.f);
            for (int i = tick - 11; i <= tick + 11; ++i)
            {
                const float x = (5.f * i - heading) * 4.f;
                if (std::abs(x) > 203.f)
                    continue;
                const int degrees = (i * 5 + 360) % 360;
                const bool major = degrees % 15 == 0;
                line(x, 31, x, major ? 20.f : 26.f, major ? muted : track, major ? 2.f : 1.f);
                if (major && std::abs(x) < 198.f)
                {
                    std::snprintf(text, sizeof(text), "%03d", degrees);
                    const bool cardinal = degrees % 45 == 0;
                    label(x, 11, cardinal ? sea : muted, cardinal ? directions[degrees / 45] : text);
                }
            }
            canvas.AddTriangleFilled(point(0, 27), point(-6, 37), point(6, 37), sea);
            std::snprintf(text, sizeof(text), "%03d", int(std::round(heading)) % 360);
            label(0, 51, white, text, 1.65f);
            std::snprintf(text, sizeof(text), "HULL  %02d", boat + 1);
            label(-150, 49, muted, text);
            if (*pilot)
                label(-79, 49, sea, pilot, .92f);
            if (course >= 0.f)
            {
                const float x = 4.f * std::remainder(course - heading, 360.f);
                if (std::abs(x) <= 203.f)
                    canvas.AddCircleFilled(point(x, 23), 3.5f * scale, amber);
                std::snprintf(text, sizeof(text), "COG  %03d", int(std::round(course)) % 360);
            }
            label(150, 49, amber, course >= 0.f ? text : "COG  ---");

            place(311, 132, 21, true);
            canvas.AddRectFilled(point(-311, 0), point(311, 132), panel, 18 * scale);
            const auto gauge = [&](float x, const char* name, const char* value, float fraction, ImU32 color)
            {
                const auto center = point(x, 72);
                const auto arc = [&](float amount, ImU32 tint)
                {
                    canvas.PathArcTo(center, 53 * scale, glm::radians(145.f), glm::radians(145.f + 250.f * amount), 56);
                    canvas.PathStroke(tint, ImDrawFlags_None, 5.f * scale);
                };
                arc(1.f, track);
                if (fraction > .001f)
                    arc(std::min(1.f, fraction), color);
                for (int i = 0; i <= 20; ++i)
                {
                    const float angle = glm::radians(145.f + 12.5f * i);
                    const float c = std::cos(angle), s = std::sin(angle);
                    const float radius = i % 5 == 0 ? 40.f : 44.f;
                    line(x + radius * c, 72 + radius * s, x + 47.f * c, 72 + 47.f * s, muted);
                }
                label(x, 69, white, value, 2.f);
                label(x, 100, color, name);
            };
            std::snprintf(text, sizeof(text), "%.2f", groundSpeed);
            gauge(-234, "SOG  U/S", text, groundSpeed / 2.f, sea);
            std::snprintf(text, sizeof(text), "%.0f", rpm);
            gauge(234, "EST RPM", text, rpm / 6000.f, amber);

            const auto control = [&](float y, const char* name, float input, const char* negative, const char* positive,
                                     const char* neutral)
            {
                label(-125, y, muted, name);
                const float x = input * 84.f;
                line(-84, y, 84, y, track, 5);
                const ImU32 tint = input < 0.f ? amber : sea;
                if (std::abs(x) > .01f)
                    line(0, y, x, y, tint, 5);
                line(0, y - 6, 0, y + 6, muted);
                canvas.AddCircleFilled(point(x, y), 5.f * scale, white);
                std::snprintf(text, sizeof(text), "%s %02d%%", input < 0.f ? negative : positive,
                              int(std::round(std::abs(input) * 100.f)));
                label(128, y, tint, input == 0.f ? neutral : text);
            };
            control(27, "THROTTLE", throttle, "REV", "FWD", "NEUTRAL");
            control(55, "RUDDER", rudder, "PORT", "STBD", "CENTER");
            line(-158, 76, 158, 76, track);
            label(-111, 92, muted, "SURGE U/S");
            std::snprintf(text, sizeof(text), "%+.2f", waterSpeed);
            label(-111, 111, white, text, 1.3f);
            label(0, 92, muted, "UNDER KEEL");
            std::snprintf(text, sizeof(text), "%.3f U", clearance);
            const bool unknown = clearance < 0.f;
            label(0, 111, grounded ? danger : shallow ? amber : white, unknown ? "---" : text, 1.3f);
            const ImU32 status = grounded ? danger : bank || shallow || unknown ? amber : sea;
            canvas.AddRectFilled(point(66, 88), point(158, 119), IM_COL32(4, 15, 23, 205), 7 * scale);
            label(112, 103, status, grounded ? "AGROUND" : bank ? "BANK" : unknown ? "NO DATA" :
                                    shallow ? "SHALLOW" : "CLEAR");
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
