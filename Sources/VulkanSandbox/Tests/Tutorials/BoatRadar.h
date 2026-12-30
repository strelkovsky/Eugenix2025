#pragma once

#include "BoatDashboard.h"
#include "BoatTraffic.h"

namespace Eugenix::Vulkan::Tutorial
{
    // A local depth chart in world XZ. The radar and the compass use the
    // selected hull's reference frame, independent of camera orbit and lag.
    struct BoatRadar
    {
        struct Settings
        {
            bool visible = true;
            bool northUp{};
            bool pathfinding = true, showGrid{}, hybrid{};
            bool dock{};
            float dockHeading{};
            float range = 2.f;
            float arrival = .08f;
            std::vector<vec2> waypoints;
            static constexpr float minimum = .5f, maximum = 6.f;
        } settings;
        BoatNavigation navigation;
        bool clicked{};

        void shortcuts()
        {
            if (ImGui::IsKeyPressed(ImGuiKey_M, false))
                settings.visible = !settings.visible;
            if (!settings.visible)
                return;
            if (ImGui::IsKeyPressed(ImGuiKey_Backspace, false))
                route.undo();
            if (ImGui::IsKeyPressed(ImGuiKey_Delete, false))
                route.clear();
            if (ImGui::IsKeyPressed(ImGuiKey_N, false))
                settings.northUp = !settings.northUp;
            if (ImGui::IsKeyPressed(ImGuiKey_Equal) || ImGui::IsKeyPressed(ImGuiKey_KeypadAdd))
                settings.range = std::max(Settings::minimum, settings.range * .8f);
            if (ImGui::IsKeyPressed(ImGuiKey_Minus) || ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract))
                settings.range = std::min(Settings::maximum, settings.range * 1.25f);
        }

        void controls()
        {
            ImGui::Checkbox("Navigation radar (M)", &settings.visible);
            if (settings.visible)
            {
                ImGui::SameLine();
                ImGui::Checkbox("North up (N)", &settings.northUp);
                ImGui::SliderFloat("Radar range", &settings.range, Settings::minimum, Settings::maximum,
                                   "%.2f U", ImGuiSliderFlags_AlwaysClamp);
                ImGui::TextDisabled("+/- zoom   Sand: shore   Amber: draft limit");
                ImGui::TextDisabled("Click map to append   Shift+click to replace");
                ImGui::SliderFloat("Arrival radius", &settings.arrival, .02f, .5f, "%.2f U", ImGuiSliderFlags_AlwaysClamp);
                if (ImGui::Button("Undo (Backspace)"))
                    route.undo();
                ImGui::SameLine();
                if (ImGui::Button("Clear route (Del)"))
                    route.clear();
            }
        }

        void report() const
        {
            if (navigation.hybrid.revision)
                std::printf("glTF hybrid | searches %u | shifts %u | astern %u | radius %.5f | limited %d\n",
                            navigation.hybrid.revision, navigation.shifts, navigation.asternFrames,
                            navigation.hybrid.radius, int(navigation.hybrid.limited));
            if (navigation.plans)
                std::printf("glTF pathfinding | grids %u | plans %u | expanded %u | detours %u | failures %u\n",
                            navigation.builds, navigation.plans, navigation.expanded, navigation.detours, navigation.failures);
            if (route.count || notice > 0.f)
                std::printf("glTF route | points %zu | reached %zu | distance %.5f | total %.5f | bearing %.4f | "
                            "leg %d | position %.5f %.5f | notice %s\n", route.count, route.next, route.distance,
                            route.remaining, bearing, int(leg), route.position.x, route.position.y, notice > 0.f ? message : "-");
            if (active)
                std::printf("glTF radar | north %d | range %.4f | contacts %u | nearest %.5f | "
                            "bow %.5f %.5f | track %.5f %.5f | depth %.5f | shore %zu | limit %zu | "
                            "unknown %u | charts %u\n", int(settings.northUp), settings.range, contacts, nearest,
                            bow.x, bow.y, track.x, track.y, depth, shore.size(), limit.size(), unknown, charts);
        }

        const BoatRoute& updateRoute(const InstancedScene& scene, const Buoyancy::Body& hull, int boat)
        {
            for (const auto& p : settings.waypoints)
                if (!addPoint(scene, p, hull.keel, false))
                {
                    std::printf("glTF route rejected | waypoint %zu | %s\n", route.count + 1, message);
                    route.clear();
                    break;
                }
            settings.waypoints.clear();
            navigate(scene, boat, hull.footprint().center, hull.keel);
            return route;
        }

        bool finalDock() const { return settings.dock && route.pending() && route.next + 1 == route.count; }
        float dockDistance(vec2 position) const
        {
            return route.count ? distance(position, route.points[route.count - 1]) : 0.f;
        }
        bool atBerth() const { return settings.dock && route.count && !route.pending(); }
        void finishDock()
        {
            route.next = route.count;
            route.distance = route.remaining = 0.f;
        }

        bool clearLeg() const { return leg == Clear; }
        bool hasTarget() const { return route.pending(); }
        bool pathBlocked() const { return navigation.blocked && navigation.current(route); }

        void draw(const InstancedScene& scene, const Buoyancy& motion, const BoatDashboard& hud,
                  const BoatAvoidance& avoid, const BoatTraffic& traffic, bool show, float dt)
        {
            clicked = active = false;
            notice = std::max(0.f, notice - dt);
            if (hud.boat < 0)
            {
                route.boat = -1;
                return;
            }

            const auto& hull = motion.bodies[hud.boat];
            const auto box = hull.footprint();
            updateRoute(scene, hull, hud.boat);

            const auto size = ImGui::GetIO().DisplaySize;
            active = show && settings.visible && size.x > 0.f && size.y > 0.f;
            if (!active)
                return;
            const float level = scene.groundShading.water.x;
            const auto bed = scene.lakeBed(box.center);
            depth = bed ? std::max(0.f, level - *bed) : -1.f;
            prepareChart(scene, box.center, level, level - hull.keel);
            if (settings.showGrid && (settings.pathfinding || finalDock()))
                navigation.prepare(scene, hull);

            const vec2 right = settings.northUp ? vec2(1.f, 0.f) : box.right;
            const vec2 down = Hulls::perpendicular(right);
            const auto rotate = [&](vec2 v) { return vec2(dot(v, right), dot(v, down)); };
            bow = rotate(-Hulls::perpendicular(box.right));
            track = hud.course >= 0.f ? rotate(hull.speed / hud.groundSpeed) : vec2(0.f);

            // Keep the right-hand stats column free when the editor occupies the left.
            const bool editor = hud.viewerSize.x > 0.f;
            const bool left = !editor || hud.viewerPos.x >= size.x * .5f;
            const float start = left ? 0.f : hud.viewerPos.x + hud.viewerSize.x;
            const float end = left ? size.x : std::max(start + 180.f, size.x - 300.f);
            const float scale = std::min({size.x / 690.f, size.y / 560.f, (end - start) / 280.f,
                                          std::clamp(size.y / 900.f, 1.f, 1.65f)});
            const float cx = left ? 140.f * scale : std::min(end, size.x) - 140.f * scale;
            const float gap = editor || size.x < 1220.f * scale ? 164.f * std::clamp(size.y / 900.f, 1.f, 1.65f) : 0.f;
            const float cy = size.y - 171.f * scale - gap;
            const auto point = [&](float x, float y) { return ImVec2(cx + x * scale, cy + y * scale); };
            auto& canvas = *ImGui::GetBackgroundDrawList();
            const auto label = [&](float x, float y, ImU32 color, const char* text)
            {
                const auto p = point(x, y);
                const float fontSize = 13.f * scale;
                auto* font = ImGui::GetFont();
                const auto width = font->CalcTextSizeA(fontSize, FLT_MAX, 0.f, text).x;
                canvas.AddText(font, fontSize, {std::round(p.x - width * .5f), std::round(p.y - fontSize * .5f)}, color, text);
            };
            constexpr ImU32 white = IM_COL32(241, 252, 255, 255), cyan = IM_COL32(83, 239, 218, 255);
            constexpr ImU32 amber = IM_COL32(255, 193, 95, 255), ink = IM_COL32(4, 17, 29, 246);
            constexpr ImU32 grid = IM_COL32(193, 236, 249, 114);
            constexpr float radius = 101.f;
            const float unit = radius / settings.range;
            const BoatRoute::Map map{box.center, right, down, unit};
            const auto project = [&](vec2 world) { return map.project(world); };
            const auto pixel = [&](vec2 v) { return point(v.x, v.y); };

            const auto& io = ImGui::GetIO();
            const float header = route.count || notice > 0.f ? -198.f : -146.f;
            if (!io.WantCaptureMouse && ImGui::IsMouseClicked(0) &&
                ImGui::IsMouseHoveringRect(point(-124, header), point(124, 146), false))
            {
                clicked = true;
                const vec2 mouse = vec2(io.MousePos.x - cx, io.MousePos.y - cy) / scale;
                if (std::abs(mouse.x) <= 114.f && std::abs(mouse.y) <= 114.f &&
                    addPoint(scene, map.unproject(mouse), hull.keel, io.KeyShift))
                    navigate(scene, hud.boat, box.center, hull.keel);
            }

            if (!navigation.current(route))
                navigation.reset();
            if (route.count || notice > 0.f)
            {
                constexpr ImU32 pink = IM_COL32(255, 148, 212, 255);
                canvas.AddRectFilled(point(-124, -198), point(124, -150), ink, 10.f * scale);
                char caption[64];
                if (notice > 0.f)
                {
                    label(0, -184, amber, message);
                    label(0, -165, white, "Point not added");
                }
                else if (route.pending())
                {
                    std::snprintf(caption, sizeof(caption), "WP %02u/%02u   BRG %03d   %.2f U", unsigned(route.next + 1),
                                  unsigned(route.count), int(std::round(bearing)) % 360, route.distance);
                    label(0, -184, pink, caption);
                    const int turn = int(std::round(std::remainder(bearing - hud.heading, 360.f)));
                    const auto ticket = traffic.junctions.status(hud.boat);
                    if (ticket.recovering && ticket.rank >= 0)
                        std::snprintf(caption, sizeof(caption), "RECOVERY   %s", ticket.waiting() ? "YIELD" : "PASS");
                    else if (ticket.deferred)
                        std::snprintf(caption, sizeof(caption), "WAIT   ROUTE CONFLICT");
                    else if (ticket.reserved && !ticket.waiting())
                        std::snprintf(caption, sizeof(caption), "NEXT JUNCTION RESERVED");
                    else if (ticket.localOnly && ticket.rank == 0)
                        std::snprintf(caption, sizeof(caption), "LOCAL   CHECK NEXT ON ARRIVAL");
                    else if (ticket.speedLimit > 0.f)
                        std::snprintf(caption, sizeof(caption), "WAVE   %.2f U/S", ticket.speedLimit);
                    else if (ticket.approaching)
                        std::snprintf(caption, sizeof(caption), "APPROACH    ETA %.1f S", ticket.entry);
                    else if (ticket.waiting())
                        std::snprintf(caption, sizeof(caption), "WAIT %02d    %.1f S", ticket.rank, ticket.seconds);
                    else if (ticket.rank == 0)
                        std::snprintf(caption, sizeof(caption), "JUNCTION CLEAR");
                    else if (ticket.departure.active())
                        std::snprintf(caption, sizeof(caption), "EXIT GUARD");
                    else if (navigation.blocked)
                        std::snprintf(caption, sizeof(caption), "%s",
                                      settings.hybrid && navigation.hybrid.limited ? "SEARCH LIMIT" : "NO PATH");
                    else if (avoid.rules.focus.role != BoatRules::Clear && (!avoid.avoiding || avoid.boatRisk))
                        std::snprintf(caption, sizeof(caption), "%s #%02zu   CPA %.2f",
                                      avoid.rules.label(), avoid.rules.focus.id + 1, avoid.rules.focus.distance);
                    else if (avoid.avoiding)
                        std::snprintf(caption, sizeof(caption), "%s   LEFT %.2f U",
                                      avoid.boatRisk ? "TRAFFIC" : "DEPTH", route.remaining);
                    else if (finalDock())
                        std::snprintf(caption, sizeof(caption), "DOCK %03d   ERR %+.1f",
                                      int(std::round(settings.dockHeading)) % 360,
                                      std::remainder(settings.dockHeading - hud.heading, 360.f));
                    else if (navigation.cursor + 1 < navigation.hybrid.samples.size())
                        std::snprintf(caption, sizeof(caption), "HYBRID %s   LEFT %.2f U",
                                      navigation.hybrid.samples[navigation.cursor + 1].gear < 0 ? "REV" : "FWD",
                                      route.remaining);
                    else if (navigation.detour() && !navigation.sailing.links.empty())
                        std::snprintf(caption, sizeof(caption), "NET %zu    LEFT %.2f U",
                                      navigation.sailing.links.size(), route.remaining);
                    else if (navigation.detour() && navigation.passage.mode != BoatChannel::Outside)
                        std::snprintf(caption, sizeof(caption), "%s    LEFT %.2f U",
                                      navigation.passage.label(), route.remaining);
                    else if (navigation.detour())
                        std::snprintf(caption, sizeof(caption), "A*   BEND %zu/%zu",
                                      navigation.next + 1, navigation.bends.size());
                    else if (leg != Clear)
                        std::snprintf(caption, sizeof(caption), "%s    LEFT %.2f U",
                                      leg == Unknown ? "NO DATA" : "SHOAL", route.remaining);
                    else
                        std::snprintf(caption, sizeof(caption), "%s %03d    LEFT %.2f U",
                                      turn < 0 ? "PORT" : turn > 0 ? "STBD" : "AHEAD", std::abs(turn), route.remaining);
                    label(0, -165, !avoid.avoiding && leg == Clear ? white : amber, caption);
                }
                else if (motion.moored && atBerth())
                {
                    std::snprintf(caption, sizeof(caption), "MOORED   HDG %05.1f", hud.heading);
                    label(0, -184, cyan, caption);
                    std::snprintf(caption, sizeof(caption), "OFFSET %.3f U   ERR %+.1f", dockDistance(box.center),
                                  std::remainder(settings.dockHeading - hud.heading, 360.f));
                    label(0, -165, white, caption);
                }
                else
                    label(0, -174, cyan, "ROUTE COMPLETE");
            }

            canvas.AddRectFilled(point(-124, -146), point(124, 146), ink, 15.f * scale);
            label(-70, -129, cyan, settings.northUp ? "NORTH UP" : "HEAD UP");
            if (traffic.settings.enabled)
            {
                char count[16];
                std::snprintf(count, sizeof(count), "AI %02u", traffic.active);
                label(0, -129, amber, count);
            }
            char text[48];
            std::snprintf(text, sizeof(text), "RNG %.2f U", settings.range);
            label(68, -129, white, text);
            canvas.PushClipRect(point(-114, -114), point(114, 114), true);

            // Share grid vertices so the chart fits in a single ImGui batch.
            canvas.PrimReserve(6 * cells * cells, stride * stride);
            const auto base = canvas._VtxCurrentIdx;
            const auto uv = ImGui::GetFontTexUvWhitePixel();
            for (const auto& v : samples)
            {
                const bool oriented = settings.hybrid || finalDock();
                const bool excluded = settings.showGrid && (settings.pathfinding || finalDock()) && navigation.builds &&
                    (oriented ? !BoatHybridPath::fits(navigation.grid, {v.world, box.right}, box.half)
                              : !navigation.grid.open(navigation.grid.cell(v.world)));
                canvas.PrimWriteVtx(pixel(project(v.world)), uv, excluded ? IM_COL32(116, 64, 83, 242) : v.color);
            }
            for (int z = 0; z < cells; ++z)
                for (int x = 0; x < cells; ++x)
                {
                    const auto a = base + z * stride + x;
                    for (int offset : {0, 1, stride, stride, 1, stride + 1})
                        canvas.PrimWriteIdx(ImDrawIdx(a + offset));
                }

            for (const auto& edge : limit)
                canvas.AddLine(pixel(project(edge.a)), pixel(project(edge.b)), amber, scale);
            for (const auto& edge : shore)
                canvas.AddLine(pixel(project(edge.a)), pixel(project(edge.b)), IM_COL32(252, 231, 173, 255), 1.6f * scale);

            const auto& network = traffic.settings.network;
            if (network.enabled)
            {
                for (const auto& link : network.links)
                {
                    const auto& bounds = link.channel;
                    const float edge = .5f * bounds.width, strip = .5f * bounds.gap;
                    const auto at = [&](float t, float x) { return pixel(project(link.at(t, x))); };
                    const int steps = std::min(link.samples(), 32);
                    for (int j = 0; j < steps; ++j)
                    {
                        const float a = float(j) / steps, b = float(j + 1) / steps;
                        if (strip > 0.f)
                            canvas.AddQuadFilled(at(a, -strip), at(b, -strip), at(b, strip), at(a, strip),
                                                 IM_COL32(255, 131, 201, 115));
                        else
                            canvas.AddLine(at(a, 0), at(b, 0), grid, scale);
                        canvas.AddLine(at(a, edge), at(b, edge), IM_COL32(127, 255, 177, 235), 1.5f * scale);
                        canvas.AddLine(at(a, -edge), at(b, -edge), IM_COL32(255, 222, 130, 235), 1.5f * scale);
                    }
                    for (float sign : {1.f, -1.f})
                    {
                        const auto d = rotate(link.tangent(.5f)) * sign;
                        const auto n = Hulls::perpendicular(d);
                        const auto p = project(link.at(.5f, sign * bounds.offset()));
                        canvas.AddTriangleFilled(pixel(p + d * 5.f), pixel(p - d * 4.f + n * 3.f),
                                                 pixel(p - d * 4.f - n * 3.f), sign > 0 ? cyan : amber);
                    }
                    canvas.AddCircle(at(0, 0), scale * 4.f, white, 12, 1.5f * scale);
                    canvas.AddCircle(at(1, 0), scale * 4.f, white, 12, 1.5f * scale);
                }
            }

            for (const auto& zone : traffic.junctions.zones)
            {
                const vec2 p = project(zone.center);
                const bool granted = zone.granted(hud.boat);
                const ImU32 color = granted ? cyan : amber;
                canvas.AddCircle(pixel(p), zone.radius * unit * scale, color, 32, 2.f * scale);
                if (std::max(std::abs(p.x), std::abs(p.y)) < 90.f)
                {
                    char name[24];
                    if (zone.grants.size() > 1)
                        std::snprintf(name, sizeof(name), "GO x%zu", zone.grants.size());
                    else if (!zone.grants.empty())
                        std::snprintf(name, sizeof(name), "GO %02zu", zone.grants.front().id + 1);
                    else
                        std::snprintf(name, sizeof(name), "BUSY");
                    const auto pos = p + vec2(0, -zone.radius * unit - 9.f);
                    canvas.AddRectFilled(pixel(pos - vec2(22, 8)), pixel(pos + vec2(22, 8)), ink, 4.f * scale);
                    label(pos.x, pos.y, color, name);
                }
            }

            const auto& channel = traffic.settings.channel;
            if (channel.enabled && channel.valid())
            {
                const vec2 axis = channel.axis(), side = channel.right();
                const auto at = [&](vec2 p, float lateral) { return pixel(project(p + side * lateral)); };
                const float gap = .5f * channel.gap;
                if (gap > 0.f)
                    canvas.AddQuadFilled(at(channel.a, -gap), at(channel.b, -gap), at(channel.b, gap),
                                         at(channel.a, gap), IM_COL32(255, 131, 201, 115));
                else
                    canvas.AddLine(at(channel.a, 0.f), at(channel.b, 0.f), grid, scale);

                const float length = glm::distance(channel.a, channel.b);
                for (float sign : {1.f, -1.f})
                {
                    const float edge = sign * .5f * channel.width;
                    const ImU32 tint = sign > 0.f ? IM_COL32(127, 255, 177, 235) : IM_COL32(255, 222, 130, 235);
                    canvas.AddLine(at(channel.a, edge), at(channel.b, edge), tint, 1.8f * scale);
                    // Repeat arrows only over the visible part of long channels.
                    const float along = dot(box.center - channel.a, axis);
                    const float step = std::min(length, 44.f / unit);
                    const float first = std::max(0.f, std::floor((along - 2.f * settings.range) / step));
                    for (int i = 0; i < 12; ++i)
                    {
                        const float distance = (first + i + .5f) * step;
                        if (distance > length)
                            break;
                        const vec2 p = project(channel.a + axis * distance + side * (sign * channel.offset()));
                        const vec2 d = rotate(axis) * sign, n = rotate(side);
                        canvas.AddTriangleFilled(pixel(p + d * 5.f), pixel(p - d * 4.f + n * 3.f),
                                                 pixel(p - d * 4.f - n * 3.f), tint);
                    }
                }
            }

            const auto center = point(0, 0);
            canvas.AddCircle(center, radius * scale, grid, 96, 1.5f * scale);
            canvas.AddCircle(center, .5f * radius * scale, grid, 64);
            for (int i = 0; i < 36; ++i)
            {
                const float angle = glm::radians(10.f * i);
                const auto d = rotate(vec2(std::sin(angle), -std::cos(angle)));
                const bool major = i % 9 == 0;
                canvas.AddLine(pixel(d * (major ? 91.f : 97.f)), pixel(d * radius), major ? white : grid, scale);
                if (major)
                {
                    const auto p = d * 106.f;
                    constexpr const char* compass[] = {"N", "E", "S", "W"};
                    canvas.AddCircleFilled(pixel(p), 7.f * scale, ink);
                    label(p.x, p.y, i ? white : cyan, compass[i / 9]);
                }
            }

            // Cyan is the bow. Amber is course over ground, including drift and reverse.
            canvas.AddLine(center, pixel(bow * 44.f), cyan, 1.7f * scale);
            if (hud.course >= 0.f)
            {
                for (int i = 0; i < 6; ++i)
                    canvas.AddLine(pixel(track * (14.f + 10.f * i)), pixel(track * (19.f + 10.f * i)), amber, 2.f * scale);
                canvas.AddCircleFilled(pixel(track * 75.f), 3.f * scale, amber);
            }
            drawRoute(canvas, map, scale, pixel, label);
            if (avoid.avoiding)
            {
                constexpr ImU32 mint = IM_COL32(133, 255, 158, 255);
                constexpr ImU32 warning = IM_COL32(255, 106, 65, 255);
                ImVec2 last = center;
                for (int i = 0; i < avoid.path.count; ++i)
                {
                    const auto p = pixel(project(avoid.path.points[i]));
                    canvas.AddLine(last, p, mint, 2.5f * scale);
                    last = p;
                }
                const auto risk = pixel(project(avoid.danger));
                canvas.AddCircle(risk, 7.f * scale, warning, 16, 2.f * scale);
                canvas.AddCircleFilled(risk, 2.f * scale, warning);
            }
            const auto marker = [&](vec2 p, vec2 direction, ImU32 color, float r)
            {
                const vec2 side = Hulls::perpendicular(direction);
                canvas.AddCircleFilled(pixel(p), (r + 2.f) * scale, ink);
                canvas.AddTriangleFilled(pixel(p + direction * r), pixel(p + (side * .65f - direction * .7f) * r),
                                         pixel(p - (side * .65f + direction * .7f) * r), color);
            };
            contacts = 0;
            nearest = -1.f;
            for (size_t i = 0; i < motion.bodies.size(); ++i)
            {
                const auto& other = motion.bodies[i];
                if (i == size_t(hud.boat) || !other.visible || !other.wet)
                    continue;
                const auto target = other.footprint();
                const float distance = length(target.center - box.center);
                if (distance > settings.range)
                    continue;
                ++contacts;
                nearest = nearest < 0.f ? distance : std::min(nearest, distance);
                auto p = project(target.center);
                // At close quarters lead the symbol away from our bow.
                if (length(p) < 23.f)
                {
                    const vec2 anchor = p;
                    p = length(p) > .001f ? normalize(p) * 23.f : vec2(23.f, 0.f);
                    canvas.AddLine(pixel(anchor), pixel(p), white, scale);
                }
                ImU32 tint = white;
                if (const auto* agent = traffic.find(i); agent && agent->command && agent->route.pending())
                {
                    tint = agent->avoid.avoiding ? amber : IM_COL32(133, 255, 158, 255);
                    const auto& nav = agent->navigation;
                    const auto goal = nav.detour() ? nav.bends[nav.next] : agent->route.points[agent->route.next];
                    const vec2 destination = project(goal);
                    canvas.AddLine(pixel(project(target.center)), pixel(destination), tint, 1.2f * scale);
                    canvas.AddCircle(pixel(destination), 3.f * scale, tint, 12, 1.5f * scale);
                }
                if (avoid.rules.focus.role != BoatRules::Clear && avoid.rules.focus.id == i)
                    canvas.AddCircle(pixel(p), 12.f * scale, amber, 24, 1.5f * scale);
                marker(p, rotate(-Hulls::perpendicular(target.right)), tint, 7.f);
                std::snprintf(text, sizeof(text), "%02zu", i + 1);
                const float side = p.x < 0.f ? -1.f : 1.f;
                const float x = p.x + side * (std::abs(p.x) < 84.f ? 19.f : -19.f);
                canvas.AddRectFilled(point(x - 9, p.y - 7), point(x + 9, p.y + 7), ink, 3 * scale);
                label(x, p.y, white, text);
            }
            marker(vec2(0.f), bow, cyan, 10.f);
            canvas.PopClipRect();
            std::snprintf(text, sizeof(text), "DEP %.3f U", depth);
            label(-68, 129, cyan, depth >= 0.f ? text : "DEP ---");
            std::snprintf(text, sizeof(text), "NEAR %.2f U", nearest);
            label(62, 129, white, contacts ? text : "NO CONTACT");
        }

      private:
        BoatRoute route;
        const char* message{};
        float notice{};
        float bearing{};
        enum Water { Clear, Shoal, Unknown } leg = Clear;

        static Water checkDepth(const InstancedScene& scene, vec2 p, float keel)
        {
            const auto bed = scene.lakeBed(p);
            if (!bed)
                return Unknown;
            return *bed >= keel ? Shoal : Clear;
        }

        bool addPoint(const InstancedScene& scene, vec2 p, float keel, bool replace)
        {
            const auto status = checkDepth(scene, p, keel);
            if (status == Clear && route.add(p, replace))
            {
                notice = 0.f;
                return true;
            }
            message = status == Unknown ? "NO DEPTH DATA" : status == Shoal ? "TOO SHALLOW" : "ROUTE FULL";
            notice = 2.f;
            return false;
        }

        void navigate(const InstancedScene& scene, int boat, vec2 center, float keel)
        {
            route.advance(boat, center, settings.arrival, settings.dock);
            bearing = 0.f;
            leg = Clear;
            if (!route.pending())
                return;
            const vec2 destination = route.points[route.next];
            bearing = BoatDashboard::bearing(destination - center);
            // Advisory centreline only. Keep the physics solver authoritative.
            const int steps = std::clamp(int(std::ceil(route.distance * HeightField::scale)), 1, 256);
            for (int i = 0; i <= steps; ++i)
            {
                const auto p = mix(center, destination, float(i) / float(steps));
                leg = checkDepth(scene, p, keel);
                if (leg != Clear)
                    break;
            }
        }

        template <class Pixel, class Label>
        void drawRoute(ImDrawList& canvas, const BoatRoute::Map& map, float scale, Pixel pixel, Label label) const
        {
            if (!route.pending())
                return;
            constexpr ImU32 ink = IM_COL32(12, 16, 33, 244);
            constexpr ImU32 next = IM_COL32(255, 126, 201, 255);
            constexpr ImU32 future = IM_COL32(229, 208, 255, 255);
            constexpr ImU32 gold = IM_COL32(255, 217, 101, 255);
            const auto& path = navigation.hybrid.samples;
            const auto color = !path.empty() ? (path.back().gear < 0 ? next : gold)
                             : navigation.detour() ? gold : leg == Clear ? next : IM_COL32(255, 129, 80, 255);
            vec2 start(0.f);
            for (size_t i = navigation.cursor + 1; i < path.size(); ++i)
            {
                const bool shift = i + 1 < path.size() && path[i].gear != path[i + 1].gear;
                if (!shift && i + 1 < path.size() && i % 3)
                    continue;
                const auto end = map.project(path[i].pose.center);
                canvas.AddLine(pixel(start), pixel(end), ink, 5.f * scale);
                canvas.AddLine(pixel(start), pixel(end), path[i].gear < 0 ? next : gold, 2.5f * scale);
                if (shift)
                    canvas.AddCircleFilled(pixel(end), 4.f * scale, IM_COL32_WHITE);
                start = end;
            }
            for (size_t i = navigation.next; i < navigation.bends.size(); ++i)
            {
                const auto end = map.project(navigation.bends[i]);
                canvas.AddLine(pixel(start), pixel(end), ink, 5.f * scale);
                canvas.AddLine(pixel(start), pixel(end), gold, 2.5f * scale);
                if (navigation.sailing.links.empty())
                    canvas.AddCircleFilled(pixel(end), 4.f * scale, gold);
                start = end;
            }
            for (size_t i = route.next; i < route.count; ++i)
            {
                const auto end = map.project(route.points[i]);
                if (i != route.next || !navigation.blocked)
                {
                    canvas.AddLine(pixel(start), pixel(end), ink, 4.f * scale);
                    canvas.AddLine(pixel(start), pixel(end), i == route.next ? color : future, 2.f * scale);
                }
                start = end;
            }
            for (size_t i = route.count; i-- > route.next;)
            {
                const auto p = map.project(route.points[i]);
                if (std::max(std::abs(p.x), std::abs(p.y)) > 104.f)
                {
                    if (i == route.next)
                    {
                        const vec2 axis = normalize(p), side = Hulls::perpendicular(axis);
                        const vec2 tip = axis * 99.f;
                        canvas.AddTriangleFilled(pixel(tip), pixel(tip - axis * 14.f + side * 7.f),
                                                 pixel(tip - axis * 14.f - side * 7.f), color);
                    }
                    continue;
                }
                const bool current = i == route.next;
                if (settings.dock && i + 1 == route.count)
                {
                    const auto bow = -Hulls::perpendicular(BoatHybridPath::headingAxis(settings.dockHeading));
                    const vec2 axis(dot(bow, map.right), dot(bow, map.down));
                    const vec2 tip = p + axis * 26.f;
                    const vec2 side = Hulls::perpendicular(axis) * 5.f;
                    constexpr ImU32 mint = IM_COL32(83, 239, 218, 255);
                    canvas.AddLine(pixel(p - axis * 18.f), pixel(tip), mint, 2.f * scale);
                    canvas.AddTriangleFilled(pixel(tip), pixel(tip - axis * 9.f + side),
                                             pixel(tip - axis * 9.f - side), mint);
                }
                if (current)
                {
                    const float radius = finalDock() ? std::min(settings.arrival, .05f) : settings.arrival;
                    canvas.AddCircle(pixel(p), radius * map.pixelsPerUnit * scale, color, 48, scale);
                }
                // Keep the true centre of the arrival circle fixed when the
                // boat would otherwise obscure the waypoint number.
                vec2 badge = p;
                if (length(p) < 24.f)
                {
                    badge = length(p) > .001f ? normalize(p) * 24.f : vec2(0.f, -24.f);
                    canvas.AddLine(pixel(p), pixel(badge), current ? color : future, 2.f * scale);
                }
                canvas.AddCircleFilled(pixel(badge), 10.f * scale, ink);
                canvas.AddCircleFilled(pixel(badge), 9.f * scale, current ? color : future);
                char number[8];
                std::snprintf(number, sizeof(number), "%u", unsigned(i + 1));
                label(badge.x, badge.y, ink, number);
            }
        }

        // Half-width 1.8 radii covers the rotated square (114/101 * sqrt(2))
        // plus up to 0.125 radii of motion from the snapped chart centre.
        static constexpr int cells = 90, stride = cells + 1;
        struct Sample
        {
            vec2 world;
            float depth;
            ImU32 color;
        };
        struct Edge { vec2 a, b; };
        LakePages layout;
        std::vector<Sample> samples;
        std::vector<Edge> shore, limit;
        vec2 origin{}; // Chart centre in grid cells.
        vec2 bow{}, track{};
        float range{}, water{}, draft{}, nearest{}, depth{};
        uint32_t charts{}, contacts{}, unknown{};
        bool active{};

        static void isoline(std::vector<Edge>& lines, const Sample& a, const Sample& b, const Sample& c, float value)
        {
            const bool x = a.depth < value, y = b.depth < value, z = c.depth < value;
            if (x == y && y == z)
                return;
            const auto crossing = [&](const Sample& p, const Sample& q)
            {
                return mix(p.world, q.world, (value - p.depth) / (q.depth - p.depth));
            };
            if (x == y)
                lines.push_back({crossing(c, a), crossing(c, b)});
            else if (x == z)
                lines.push_back({crossing(b, a), crossing(b, c)});
            else
                lines.push_back({crossing(a, b), crossing(a, c)});
        }

        void prepareChart(const InstancedScene& scene, vec2 position, float level, float keelDepth)
        {
            // Re-centre by whole cells so the overlap samples exactly the same terrain.
            const float step = settings.range / 25.f;
            const vec2 center = glm::round(position / (6.f * step)) * 6.f;
            const bool changed = layout.update(scene);
            if (!changed && origin == center && range == settings.range && water == level && draft == keelDepth)
                return;
            ++charts;
            origin = center;
            range = settings.range;
            water = level;
            draft = keelDepth;
            shore.clear();
            limit.clear();
            unknown = 0;
            samples.resize(stride * stride);
            const auto shade = [&](float d)
            {
                if (d <= 0.f)
                    return IM_COL32(95, 114, 78, 255);
                if (d <= draft)
                    return IM_COL32(150, 100, 54, 255);
                const float t = std::clamp((d - draft) / .16f, 0.f, 1.f);
                return IM_COL32(21, int(134 - t * 88), int(146 - t * 72), 255);
            };
            for (int z = 0; z < stride; ++z)
                for (int x = 0; x < stride; ++x)
                {
                    const vec2 p = (origin + vec2(x - cells / 2, z - cells / 2)) * step;
                    const auto bed = scene.lakeBed(p);
                    auto& sample = samples[z * stride + x];
                    if (bed)
                        sample = {p, water - *bed, shade(water - *bed)};
                    else
                    {
                        sample = {p, NAN, IM_COL32(54, 60, 69, 255)};
                        ++unknown;
                    }
                }
            const auto triangle = [&](const Sample& a, const Sample& b, const Sample& c)
            {
                if (!std::isfinite(a.depth) || !std::isfinite(b.depth) || !std::isfinite(c.depth))
                    return;
                isoline(shore, a, b, c, 0.f);
                isoline(limit, a, b, c, draft);
            };
            for (int z = 0; z < cells; ++z)
                for (int x = 0; x < cells; ++x)
                {
                    const auto i = z * stride + x;
                    triangle(samples[i], samples[i + 1], samples[i + stride]);
                    triangle(samples[i + stride + 1], samples[i + 1], samples[i + stride]);
                }
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
