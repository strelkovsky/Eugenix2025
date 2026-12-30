#include "Tutorials/BoatAvoidance.h"
#include "Tutorials/BoatReservations.h"
#include "Tutorials/BoatTrajectory.h"
#include <cstdio>

using namespace Eugenix::Vulkan::Tutorial;

#define CHECK(expression) \
    if (!(expression)) \
    { \
        std::fprintf(stderr, "Check failed at line %d: %s\n", __LINE__, #expression); \
        return 1; \
    }

int main()
{
    using glm::vec2;
    BoatTrajectory straight;
    straight.plan = {{0, 0}, {0, 0}, {1, 0}, {1, 1}};
    CHECK(straight.project({-.5f, 0}) == vec2(0, 0));
    CHECK(straight.project({.8f, .5f}) == vec2(1.f, .5f));
    CHECK(straight.project({1, 2}) == vec2(1, 1));
    straight.observe({0, .1f});
    straight.observe({.5f, .1f});
    straight.measure();
    const auto stationCount = straight.samples;
    CHECK(stationCount >= 20 && stationCount <= 21 && stationCount == straight.trail.size());
    CHECK(std::abs(straight.error - .1f) < 1e-5f && std::abs(straight.rms() - .1f) < 1e-5f);
    CHECK(std::abs(straight.peak - .1f) < 1e-5f && straight.peakCurvature == 0.f);
    for (int i = 0; i < 250; ++i)
        straight.observe(straight.tip);
    CHECK(straight.samples == stationCount);
    straight.observe({9.f, .1f});
    CHECK(straight.trail.size() == BoatTrajectory::capacity && straight.samples > BoatTrajectory::capacity);

    BoatTrajectory arcTrace;
    for (int i = 0; i <= 400; ++i)
    {
        const float angle = i * .004f;
        arcTrace.observe(.3f * vec2(std::cos(angle), std::sin(angle)));
    }
    arcTrace.measure();
    CHECK(arcTrace.samples == 0 && arcTrace.error == 0.f && arcTrace.rms() == 0.f);
    CHECK(std::abs(arcTrace.radius(arcTrace.curvature) - .3f) < .002f);

    for (float angle : {0.f, 1.57f, -2.73f})
    {
        const vec2 right(std::cos(angle), std::sin(angle));
        for (float range : {.5f, 2.f, 6.f})
        {
            const BoatRoute::Map map{{.4f, -.3f}, right, {-right.y, right.x}, 101.f / range};
            const vec2 pixel(73.f, -49.f);
            CHECK(glm::distance(map.project(map.unproject(pixel)), pixel) < .001f);
        }
    }

    BoatRoute route;
    route.advance(0, {0, 0}, .05f);
    CHECK(route.add({1, 0}) && route.add({2, 0}) && route.add({1, 0}));
    route.advance(0, {0, 0}, .05f);
    CHECK(route.distance == 1.f && route.remaining == 3.f);
    route.advance(0, {3, 0}, .05f);
    CHECK(route.next == 2 && route.remaining == 2.f);
    route.advance(1, {0, 0}, .05f);
    CHECK(route.next == 2);
    route.advance(1, {1, 0}, .05f);
    CHECK(!route.pending() && route.remaining == 0.f);

    CHECK(route.add({2, 1}) && route.count == 1);
    route.advance(1, {3, 0}, .05f);
    CHECK(route.pending());
    route.undo();
    CHECK(route.count == 0);
    for (size_t i = 0; i < BoatRoute::capacity; ++i)
        CHECK(route.add({float(i), 1}));
    CHECK(!route.add({100, 1}));
    CHECK(route.add({4, 2}, true) && route.count == 1 && route.points[0] == vec2(4, 2));
    BoatAutopilot pilot;
    const auto command = [&](vec2 velocity, float dt = 1.f / 120.f)
    {
        route.advance(0, {0, 0}, .08f);
        return pilot.step(route, {1, 0}, velocity, {0, 0}, 0.f, 1.8f, .5f, .08f, dt);
    };
    pilot.engage(0);
    CHECK(route.add({0, -1}, true));
    const auto normal = command({0.f, -.2f});
    pilot.approachLimit = .06f;
    CHECK(command({0.f, -.2f}).x < 0.f && pilot.cruise == BoatAutopilot::defaultSpeed);
    pilot.engage(0);
    CHECK(pilot.approachLimit == 0.f && command({0.f, -.2f}) == normal);
    CHECK(route.add({1, -1}, true));
    const auto right = command({});
    CHECK(right.x > 0.f && right.x <= 1.f && right.y > 0.f && right.y <= 1.f);
    CHECK(route.add({-1, -1}, true));
    CHECK(command({}).y < 0.f);

    // Curvature comes from three positions, independent of turn direction.
    CHECK(std::abs(BoatTurnPlan::bend({0, 1}, {1, 0}, {0, -1}) - 1.f) < 1e-5f);
    CHECK(BoatTurnPlan::bend({0, 0}, {0, 0}, {1, 0}) == 0.f);
    CHECK(BoatTurnPlan::bend({0, 0}, {0, 1}, {0, 2}) == 0.f);
    BoatRoute arc;
    arc.add({0, -.2f});
    arc.add({.2f, -.2f});
    arc.add({1, -.2f});
    arc.preview = arc.count;
    arc.advance(0, {0, 1}, 0.f);
    const auto distant = BoatTurnPlan::preview(arc, .4f, .3f, .45f);
    CHECK(distant.speed == .4f && distant.aim == arc.points[0]);
    arc.advance(0, {0, .4f}, 0.f);
    const auto approach = BoatTurnPlan::preview(arc, .4f, .3f, .45f);
    CHECK(approach.speed < distant.speed && approach.aim == arc.points[0]);
    arc.advance(0, {0, 0}, 0.f);
    const auto nearTurn = BoatTurnPlan::preview(arc, .4f, .3f, .45f);
    CHECK(nearTurn.speed < approach.speed && nearTurn.speed > 0.f && nearTurn.curvature > 0.f);
    CHECK(nearTurn.aim.x > .2f && nearTurn.aim.y == -.2f);
    // A hidden bend or the next itinerary leg cannot attract the helm.
    arc.preview = 1;
    const auto hidden = BoatTurnPlan::preview(arc, .4f, .3f, .45f);
    CHECK(hidden.speed == .4f && hidden.aim == arc.points[0]);
    arc.clear();
    CHECK(arc.preview == 0);

    // A positive XTE is to starboard in the direction of travel.
    // The projected segment can be behind the next steering target.
    BoatRoute lane;
    lane.add({0, .4f});
    lane.add({0, -.1f});
    lane.add({0, -.1f});
    lane.add({0, -.2f});
    lane.add({0, -1.f});
    lane.pursuit = true;
    lane.next = 3;
    lane.preview = lane.count;
    const auto pursuit = [&](float offset, float surge)
    {
        lane.advance(0, {offset, 0}, 0.f);
        return BoatTurnPlan::preview(lane, .3f, surge, .45f);
    };
    const auto slowPlan = pursuit(0, .1f), fastPlan = pursuit(0, .4f);
    CHECK(slowPlan.lookahead < fastPlan.lookahead && slowPlan.correction == 0.f);
    CHECK(std::abs(fastPlan.lookahead + fastPlan.aim.y) < 1e-5f);
    const auto portPlan = pursuit(-.08f, .4f), starboard = pursuit(.08f, .4f);
    CHECK(std::abs(starboard.lateral - .08f) < 1e-6f && portPlan.lateral == -starboard.lateral);
    CHECK(portPlan.correction < 0.f && portPlan.correction == -starboard.correction);
    CHECK(portPlan.lookahead == starboard.lookahead && portPlan.lookahead < fastPlan.lookahead);
    CHECK(pursuit(2.f, .2f).correction <= .22f);
    lane.points[4] = {.4f, -.2f};
    CHECK(pursuit(0, .4f).lookahead < fastPlan.lookahead);
    lane.preview = 4;
    const auto clipped = pursuit(0, .4f);
    CHECK(clipped.lookahead == fastPlan.lookahead && clipped.aim == lane.points[3]);

    // A visible side exit needs an earlier approach. The same geometry
    // inside a longer itinerary is still an ordinary corner.
    lane.preview = lane.count;
    lane.points[4] = {.14f, -.2f};
    const auto middle = pursuit(.04f, .2f);
    lane.terminal = true;
    const auto exitPlan = pursuit(.04f, .2f);
    CHECK(middle.correction > 0.f && exitPlan.correction == 0.f);
    CHECK(exitPlan.lookahead > middle.lookahead && exitPlan.aim == lane.points[4]);

    lane.points[4] = {0, -1.f};
    lane.preview = lane.count;
    lane.turnRadius = .35f;
    for (float sign : {-1.f, 1.f})
    {
        lane.advance(0, {sign * .12f, 0}, 0.f);
        for (float gear : {-1.f, 1.f})
        {
            BoatAutopilot tracking;
            tracking.engage(0);
            const auto helm = tracking.step(lane, {gear, 0}, {}, {}, 0.f, 1.8f, .5f, .08f, .01f);
            CHECK(gear * helm.x > 0.f && gear * sign * helm.y < 0.f);
            CHECK(std::abs(helm.y) * Hulls::Drive::steering <= 1.f / lane.turnRadius);
        }
    }
    lane.clear();
    CHECK(!lane.pursuit && !lane.terminal && lane.turnRadius == 0.f && lane.preview == 0);

    // A lateral first sample on the opposite lane must not force a
    // forward U-turn when the visible return leg runs astern.
    arc.add({.14f, .03f});
    arc.add({.14f, .7f});
    arc.preview = arc.count;
    arc.advance(0, {}, 0.f);
    BoatAutopilot returnPilot;
    returnPilot.engage(0);
    const auto reverseHelm = returnPilot.step(arc, {1, 0}, {}, {}, 0.f, 1.8f, .5f, .08f, .01f);
    CHECK(returnPilot.astern() && reverseHelm.x < 0.f && reverseHelm.y > 0.f);
    arc.advance(0, arc.points[0], .01f);
    returnPilot.step(arc, {1, 0}, {}, {}, 0.f, 1.8f, .5f, .08f, .01f);
    CHECK(returnPilot.turn.speed == returnPilot.cruise);

    // Time alone cannot complete a leg. A pinned hull releases the helm.
    for (int i = 0; i < 61; ++i)
        command({}, .1f);
    CHECK(pilot.mode == BoatAutopilot::Stalled && command({}) == vec2(0));
    pilot.engage(0);
    CHECK(route.add({0, 0}, true));
    CHECK(command({0.f, -.2f}).x < 0.f && pilot.mode == BoatAutopilot::Braking);
    CHECK(command({}) == vec2(0) && pilot.mode == BoatAutopilot::Arrived);
    CHECK(route.add({0, -1}));
    CHECK(command({}) == vec2(0) && !pilot.active());
    // A crossing contact is outside the static corridor at t=0. Only
    // extrapolating its relative motion reveals the collision ahead.
    BoatAvoidance nav;
    const Hulls::Drive drive{.5f, 7.f};
    const BoatAvoidance::Vessel own{{{0, 0}, {1, 0}, {.06f, .12f}}, {0, -.36f}, 0};
    const auto deep = [](const Hulls::Box&) { return true; };
    pilot.engage(0);
    route.advance(0, {0, 0}, .08f);
    nav.others.push_back({{{-.42f, -.55f}, {0, 1}, {.06f, .12f}}, {}, 0});
    nav.plan(pilot, route, own, drive, {}, .08f, deep);
    CHECK(!nav.avoiding);
    nav.others[0].speed = {.4f, 0.f};
    nav.plan(pilot, route, own, drive, {}, .08f, deep);
    CHECK(nav.avoiding && !nav.stopping && nav.traffic == 1 && nav.shoals == 0);
    CHECK(route.next == 0 && route.count == 1 && route.position == vec2(0));
    nav.reset();
    nav.others.clear();
    nav.plan(pilot, route, own, drive, {}, .08f, deep);
    CHECK(!nav.avoiding);
    BoatAvoidance guarded;
    const BoatReservations::Exit departure{{0.f, -.55f}, .18f};
    guarded.plan(pilot, route, own, drive, {.015f, 0.f}, .08f, deep, nullptr, departure);
    CHECK(guarded.avoiding && !guarded.stopping && !guarded.shoals && !guarded.traffic);
    CHECK(departure.blocks({0.f, 0.f}, {0.f, -1.f}));
    CHECK(!departure.blocks({0.f, -.37f}, {0.f, -.31f}));
    for (int i = 0; i < guarded.path.count; ++i)
        CHECK(!departure.blocks(i ? guarded.path.points[i - 1] : own.box.center, guarded.path.points[i]));
    nav.plan(pilot, route, own, drive, {}, .08f, [](const Hulls::Box&) { return false; });
    CHECK(nav.stopping && nav.command(own, drive, {}, pilot.cruise).x < 0.f);
    // An oncoming powerboat can cross our course long after a passive
    // boat at the same initial speed would have stopped.
    using Vessel = BoatAvoidance::Vessel;
    BoatAvoidance encounter;
    encounter.others.push_back({{{-.64f, -.55f}, {0, 1}, {.06f, .12f}}, {.4f, 0.f}, 0.f});
    const Hulls::Drive lake{1.65f, 8.f};
    encounter.plan(pilot, route, own, lake, {}, .08f, deep);
    CHECK(!encounter.avoiding);
    encounter.others.front().motion = Vessel::Powered;
    encounter.plan(pilot, route, own, lake, {}, .08f, deep);
    CHECK(encounter.avoiding && encounter.boatRisk && !encounter.stopping);
    encounter.reset();
    encounter.others.front().motion = Vessel::Moored;
    encounter.plan(pilot, route, own, lake, {}, .08f, deep);
    CHECK(!encounter.avoiding);

    // Reciprocal and crossing encounters must produce complementary roles.
    using Rules = BoatRules;
    const Vessel north{{{0, 0}, {1, 0}, {.04f, .08f}}, {0, -.3f}, 0, Vessel::Powered, 1};
    Vessel south{{{0, -1}, {-1, 0}, {.04f, .08f}}, {0, .3f}, 0, Vessel::Powered, 2};
    Vessel west{{{.65f, -.65f}, {0, -1}, {.04f, .08f}}, {-.3f, 0}, 0, Vessel::Powered, 3};
    const auto role = [](const Vessel& a, const Vessel& b, Rules::Role prior = Rules::Clear)
    {
        return Rules::assess(a, b, {}, 3.f, prior).role;
    };
    CHECK(role(north, south) == Rules::HeadOn && role(south, north) == Rules::HeadOn);
    CHECK(role(north, west) == Rules::GiveWay && role(west, north) == Rules::StandOn);
    // Close parallel lanes must not assign STAND ON to both hulls.
    south.box.center = {-.20f, -.4f};
    CHECK(role(north, south) == Rules::Clear && role(south, north) == Rules::Clear);
    south.box.center = {.55f, -1.f};
    CHECK(role(north, south) == Rules::Clear);
    south.box.center = {0, 1};
    CHECK(role(north, south) == Rules::Clear);
    south.motion = Vessel::Moored;
    CHECK(role(north, south) == Rules::Clear);

    Vessel slower{{{0, -.4f}, {1, 0}, {.04f, .08f}}, {0, -.13f}, 0, Vessel::Powered, 4};
    CHECK(role(north, slower) == Rules::Overtaking && role(slower, north) == Rules::Overtaken);
    slower.box.center = {.24f, 0};
    CHECK(role(north, slower, Rules::Overtaking) == Rules::Overtaking);
    CHECK(role(slower, north, Rules::Overtaken) == Rules::Overtaken);
    slower.box.center.y = .5f;
    CHECK(role(north, slower, Rules::Overtaking) == Rules::Clear);

    // A stand-on boat may not ignore a late conflict or a grounding hazard.
    BoatAvoidance priority;
    priority.rules.enabled = true;
    priority.others = {north};
    BoatRoute crossing;
    crossing.add({-1.f, -.65f});
    crossing.advance(0, west.box.center, .08f);
    BoatAutopilot skipper;
    skipper.engage(0);
    skipper.cruise = .3f;
    priority.plan(skipper, crossing, west, lake, {}, .08f, deep);
    CHECK(priority.maintaining && !priority.avoiding);
    priority.plan(skipper, crossing, west, lake, {}, .08f, [](const Hulls::Box&) { return false; });
    CHECK(priority.stopping && !priority.maintaining);
    priority.reset();
    west.box.center.x = .26f;
    priority.others.front().box.center.y = -.39f;
    crossing.advance(0, west.box.center, .08f);
    priority.plan(skipper, crossing, west, lake, {}, .08f, deep);
    CHECK(priority.avoiding && priority.rules.emergency && !priority.maintaining);

    // Channel guidance is expressed in chart space, independent of heading.
    BoatChannel fairway{true, {0, 1}, {0, -1}, .6f, .08f};
    CHECK(fairway.valid());
    const vec2 a(0, 1.6f), b(0, -1.6f);
    const auto outbound = fairway.plan(a, b, .04f);
    const auto inbound = fairway.plan(b, a, .04f);
    CHECK(outbound.mode == BoatChannel::Forward && inbound.mode == BoatChannel::Return);
    CHECK(outbound.entry.x > .1f && inbound.entry.x < -.1f);
    CHECK(outbound.entry.y == 1.f && inbound.entry.y == -1.f);
    CHECK(outbound.passed(outbound.entry, {.05f, .8f}) && !outbound.passed(outbound.exit, {.05f, .8f}));
    CHECK(!outbound.passed(a, b) && !inbound.passed(inbound.entry, b));
    CHECK(fairway.plan({1, 0}, {1, 2}, .04f).mode == BoatChannel::Outside);
    CHECK(fairway.plan({1, -2}, {-1, -2}, .04f).mode == BoatChannel::Outside);
    CHECK(fairway.plan(a, b, .14f).mode == BoatChannel::TooNarrow);
    const auto cross = fairway.plan({1, .2f}, {-1, -.4f}, .04f);
    CHECK(cross.mode == BoatChannel::Crossing && cross.entry.y == cross.exit.y);
    CHECK(cross.entry.x > .3f && cross.exit.x < -.3f);
    const auto merge = fairway.plan({.45f, .95f}, {.17f, -1.5f}, .04f);
    CHECK(merge.mode == BoatChannel::Forward && merge.entry.y < .8f && merge.exit.y == -1.f);
    BoatChannel diagonal{true, {-1, -1}, {1, 1}, .6f, 0};
    const auto leg = diagonal.plan({-2, -2}, {2, 2}, .04f);
    CHECK(leg.mode == BoatChannel::Forward && leg.entry.x < leg.entry.y);
    diagonal.b = diagonal.a;
    CHECK(!diagonal.valid());

    BoatNavigationGrid chart;
    std::vector<vec2> gates;
    unsigned expanded{};
    chart.build({-2, -2}, {2, 2}, .05f, .04f, [](vec2) { return true; });
    CHECK(outbound.find(chart, a, b, false, gates, expanded));
    CHECK(gates.size() == 2 && gates.front() == outbound.entry && gates.back() == outbound.exit);
    chart.build({-2, -2}, {2, 2}, .05f, .04f, [](vec2 p) { return distance(p, vec2(.17f, 0.f)) > .1f; });
    CHECK(!outbound.find(chart, a, b, false, gates, expanded) && gates.empty());
    CHECK(inbound.find(chart, b, a, false, gates, expanded));

    // The shortest usable route depends on lane depth, beam and direction.
    BoatNetwork graph;
    graph.enabled = true;
    const vec2 port(0, 1.3f), harbour(0, -1.3f), fork(.95f, 0);
    graph.links = {
        {{true, port, harbour, .4f, .04f}, {0, 0}},
        {{true, port, fork, .5f, .04f}, {.8f, 1.f}},
        {{true, fork, harbour, .5f, .04f}, {.8f, -1.f}},
    };
    BoatNetwork::Path sailing;
    const auto voyage = [&](vec2 from, vec2 to, float beam = .04f)
    {
        return graph.find(chart, from, to, beam, false, gates, sailing, expanded);
    };
    chart.build({-2, -2}, {2, 2}, .04f, .06f, [](vec2) { return true; });
    CHECK(voyage(port, harbour) && sailing.links == std::vector<int>{1});
    CHECK(gates.front().x > .1f && gates.back().x > .1f);
    CHECK(voyage(harbour, port) && sailing.links == std::vector<int>{-1});
    CHECK(gates.front().x < -.1f && gates.back().x < -.1f);
    CHECK(voyage({0, .6f}, {0, -.7f}) && sailing.links == std::vector<int>{1});
    CHECK(gates.front().y < .7f && gates.back().y > -.8f);
    const std::vector<int> bypass{2, 3};
    CHECK(voyage(port, harbour, .09f) && sailing.links == bypass);
    CHECK(!voyage(port, harbour, .15f) && gates.empty() && sailing.links.empty());
    chart.build({-2, -2}, {2, 2}, .04f, .06f, [](vec2 p) { return distance(p, vec2(.11f, 0)) > .14f; });
    CHECK(voyage(port, harbour) && sailing.links == bypass);
    CHECK(sailing.end > 10 && gates[sailing.end / 2].x > .8f);
    for (size_t i = 1; i < gates.size(); ++i)
        CHECK(chart.visible(chart.cell(gates[i - 1]), chart.cell(gates[i])));
    graph.links.pop_back();
    CHECK(!voyage(port, harbour) && gates.empty());
    graph.links[0].control = vec2(0, 2);
    CHECK(!graph.links[0].valid());

    graph.demo();
    chart.build({-2, -2}, {2, 2}, .04f, .06f, [](vec2) { return true; });
    CHECK(voyage({0, .38f}, {.86f, -1.38f}));
    CHECK(sailing.links.size() == 2 && sailing.links[0] == 1 && sailing.links[1] == 2);
    CHECK(voyage({0, .38f}, {-.86f, -1.38f}));
    CHECK(sailing.links.size() == 2 && sailing.links[1] == 3);
    CHECK(voyage({0, -.38f}, {-.86f, 1.38f}) && sailing.links[0] == -1 && sailing.links[1] == 4);

    // A crossing of polylines alone must not create a junction.
    graph.links = {
        {{true, {0, 1}, {0, -1}, .4f, .04f}, {0, 0}},
        {{true, {-1, 0}, {1, 0}, .4f, .04f}, {0, 0}},
    };
    CHECK(!voyage({0, 1}, {1, 0}));
    graph.links.clear();
    for (vec2 arm : {vec2(0, 1), vec2(0, -1), vec2(-1, 0), vec2(1, 0)})
        graph.links.push_back({{true, {0, 0}, arm, .4f, .04f}, arm * .5f});
    CHECK(voyage({0, 1}, {1, 0}));
    CHECK(sailing.links.size() == 2 && sailing.links[0] == -1 && sailing.links[1] == 4);

    CHECK(sailing.junctions.size() == 1);
    const auto gate = sailing.junctions.front();
    CHECK(gate.center == vec2(0, 0) && gate.radius == .2f);
    CHECK(!sailing.approach(0, {0, 1}, .05f, .3f));
    CHECK(sailing.approach(0, {0, .45f}, .05f, .3f));
    CHECK(sailing.approach(gate.exit, {.21f, 0}, .05f, .3f));
    CHECK(!sailing.approach(gate.exit, {.31f, 0}, .05f, .3f));

    // Equal arrival times are deterministic. Late boats cannot jump
    // the queue, and a manual occupant blocks entry even without a route.
    BoatReservations tickets;
    tickets.contacts = {{true, {0, .45f}, .05f, gate}, {true, {.45f, 0}, .05f, gate},
                        {true, {0, -.45f}, .05f, {}}, {true, {0, 0}, .05f, {}}};
    tickets.resolve(.01f);
    CHECK(tickets.status(0).rank == 1 && tickets.status(1).rank == 2);
    tickets.contacts[3].visible = false;
    tickets.resolve(.01f);
    CHECK(tickets.status(0).rank == 0 && tickets.status(1).waiting());
    tickets.contacts[0].position = {.08f, .1f};
    tickets.contacts[2].request = gate;
    tickets.resolve(5.f);
    CHECK(tickets.status(0).rank == 0 && tickets.expired == 0 && tickets.peak == 2);
    tickets.contacts[0].request.reset();
    tickets.resolve(.01f);
    CHECK(tickets.status(1).waiting() && tickets.status(0).rank == -1);
    tickets.contacts[0].visible = false;
    tickets.resolve(.01f);
    CHECK(tickets.status(1).rank == 0 && tickets.status(2).rank == 1);
    tickets.resolve(4.1f);
    CHECK(tickets.expired == 1 && tickets.status(2).rank == 0 && tickets.status(1).rank == 1);
    tickets.contacts[2].visible = false;
    tickets.resolve(.01f);
    CHECK(tickets.status(1).rank == 0 && tickets.status(1).grants == 2);
    auto remote = gate;
    remote.center = {1, 1};
    tickets.contacts[0] = {true, {1, .6f}, .05f, remote};
    tickets.resolve(.01f);
    CHECK(tickets.zones.size() == 2 && tickets.status(0).rank == 0 && tickets.status(1).rank == 0);
    tickets.reset();
    CHECK(tickets.status(1).rank == -1 && tickets.zones.empty() && tickets.releases == 0);

    // Real connectors on the same chart. Opposite starboard tracks
    // are clear, while crossing, merging and oversize movements are not.
    CHECK(voyage({0, 1}, {0, -1}));
    CHECK(sailing.junctions.size() == 1);
    const auto northbound = sailing.junctions.front();
    CHECK(voyage({0, -1}, {0, 1}));
    CHECK(sailing.junctions.size() == 1);
    const auto southbound = sailing.junctions.front();
    CHECK(voyage({1, 0}, {-1, 0}));
    CHECK(sailing.junctions.size() == 1);
    const auto westbound = sailing.junctions.front();
    CHECK(voyage({-1, 0}, {1, 0}));
    CHECK(sailing.junctions.size() == 1);
    const auto eastbound = sailing.junctions.front();
    CHECK(northbound.compatible(southbound, .05f, .05f) && westbound.compatible(eastbound, .05f, .05f));
    CHECK(!northbound.compatible(southbound, .11f, .11f));
    CHECK(!northbound.compatible(eastbound, .001f, .001f));
    CHECK(!gate.compatible(northbound, .01f, .01f) && !gate.compatible(eastbound, .01f, .01f));

    tickets.contacts = {{true, {.11f, .45f}, .05f, northbound}, {true, {.45f, -.11f}, .05f, westbound},
                        {true, {-.11f, -.45f}, .05f, southbound}, {true, {-.45f, .11f}, .05f, eastbound}};
    tickets.resolve(.01f, true);
    CHECK(tickets.status(0).rank == 0 && tickets.status(2).rank == 0);
    CHECK(tickets.status(1).rank == 1 && tickets.status(3).rank == 2);
    tickets.contacts[0].position.y = .01f;
    tickets.contacts[2].position.y = -.01f;
    tickets.resolve(5.f, true);
    CHECK(tickets.simultaneous == 1 && tickets.uncoordinated == 0 && tickets.expired == 0);
    tickets.contacts[0].visible = false;
    tickets.resolve(.01f, true);
    CHECK(tickets.status(1).waiting() && tickets.status(2).rank == 0);
    // A compatible latecomer must not extend an existing batch.
    tickets.contacts[0].visible = true;
    tickets.contacts[0].position.y = .45f;
    tickets.resolve(.01f, true);
    CHECK(tickets.status(0).rank == 3);
    tickets.contacts[2].visible = false;
    tickets.resolve(.01f, true);
    CHECK(tickets.status(1).rank == 0 && tickets.status(3).rank == 0 && tickets.status(0).rank == 1);
    CHECK(tickets.batches == 2 && tickets.parallel == 2 && tickets.maxBatch == 2);
    // Replanning to another exit at the same node invalidates the grant.
    tickets.contacts[3].request = northbound;
    tickets.resolve(.01f, true);
    CHECK(tickets.status(3).waiting() && tickets.status(1).rank == 0);
    tickets.contacts[2] = {true, {0, 0}, .05f, {}};
    tickets.resolve(.01f, true);
    CHECK(tickets.zones.front().grants.empty() && tickets.status(1).waiting());
    tickets.reset();

    // An open batch accepts compatible late arrivals but never lets
    // them slip past a conflicting request at the head of the queue.
    auto approachNorth = northbound, opposite = southbound, acrossNode = westbound;
    approachNorth.track[0] = {.11f, .6f};
    approachNorth.track[1] = {.11f, -.6f};
    opposite.track[0] = {-.11f, -.6f};
    opposite.track[1] = {-.11f, .6f};
    acrossNode.track[0] = {.6f, -.11f};
    acrossNode.track[1] = {-.6f, -.11f};
    approachNorth.count = opposite.count = acrossNode.count = 2;
    tickets.contacts = {{true, {.11f, .45f}, .05f, approachNorth, .3f, .3f, .13f}};
    tickets.resolve(.01f, true, true);
    CHECK(tickets.status(0).entry > .6f && tickets.status(0).clear > 2.f);
    tickets.contacts.push_back({true, {-.11f, -.45f}, .05f, opposite, .3f, .3f, .13f});
    tickets.resolve(.01f, true, true);
    CHECK(tickets.joined == 1 && tickets.status(1).rank == 0 && tickets.parallel == 1);
    tickets.contacts[1].visible = false;
    tickets.resolve(.01f, true, true);
    tickets.contacts.push_back({true, {.7f, -.11f}, .05f, acrossNode, .3f, .3f, .13f});
    tickets.resolve(.01f, true, true);
    tickets.contacts[1].visible = true;
    tickets.resolve(.01f, true, true);
    CHECK(tickets.status(2).holding() && tickets.status(1).rank == 2 && tickets.joined == 1);

    // Permission to approach is not permission to enter. A delayed
    // departure must leave the next hull stopped outside the zone.
    tickets.contacts[0].position.y = -.2f;
    tickets.resolve(.01f, true, true);
    CHECK(tickets.status(2).approaching && tickets.status(2).rank == 1 && !tickets.status(2).holding());
    CHECK(tickets.approaches == 1 && !tickets.zones.front().granted(2));
    tickets.contacts[2].position.x = .33f;
    tickets.resolve(.01f, true, true);
    CHECK(tickets.status(2).holding() && tickets.status(2).approachSeconds > 0.f);
    tickets.contacts[2].speed = 0.f;
    tickets.contacts[2].braking = .04f;
    tickets.resolve(.01f, true, true);
    CHECK(tickets.status(2).holding() && tickets.approaches == 1);
    tickets.contacts[0].visible = false;
    tickets.resolve(.01f, true, true);
    CHECK(tickets.status(2).rank == 0 && tickets.status(1).holding());
    tickets.reset();
    CHECK(!tickets.predictive && !tickets.approaches && !tickets.joined);

    // Short approaches, an unknown exit and an unexpected occupant
    // must all fall back to holding outside the intersection.
    tickets.contacts = {{true, {.11f, .4f}, .05f, approachNorth, .3f, .3f, .13f},
                        {true, {.45f, -.11f}, .05f, acrossNode, .3f, .3f, .13f}};
    tickets.resolve(.01f, true, true);
    tickets.contacts[0].position.y = -.2f;
    tickets.resolve(.01f, true, true);
    CHECK(tickets.status(1).holding() && tickets.approaches == 0);
    tickets.contacts[1].position.x = .7f;
    tickets.contacts[1].request->count = 1;
    tickets.resolve(.01f, true, true);
    CHECK(tickets.status(1).holding() && tickets.status(1).clear < 0.f);
    tickets.contacts[1].request = acrossNode;
    tickets.resolve(.01f, true, true);
    CHECK(tickets.status(1).approaching);
    tickets.contacts.push_back({true, {0, 0}, .05f, {}});
    tickets.resolve(.01f, true, true);
    CHECK(tickets.status(1).holding() && tickets.status(0).rank == 0);
    tickets.reset();

    // The lead ticket adjusts its speed to the junction's release.
    // The next ticket cannot move, and a forecast is never a grant.
    tickets.contacts = {{true, {.11f, .45f}, .05f, approachNorth, .3f, .3f, .13f},
                        {true, {.8f, -.11f}, .05f, acrossNode, .3f, .3f, .13f},
                        {true, {.9f, -.11f}, .05f, acrossNode, .3f, .3f, .13f}};
    tickets.resolve(.01f, true, true, true);
    const auto paced = tickets.status(1);
    CHECK(paced.waiting() && !paced.holding() && paced.speedLimit > 0.f && paced.speedLimit < .3f);
    CHECK(!tickets.zones.front().granted(1) && tickets.status(2).holding() && tickets.status(2).speedLimit == 0.f);
    // Following current consumes part of the reaction margin. Reversing
    // it must not make the scheduler count ground speed twice.
    tickets.resolve(.01f, true, true, true, {-.015f, 0.f});
    CHECK(tickets.status(1).speedLimit > 0.f && tickets.status(1).speedLimit < paced.speedLimit);
    tickets.resolve(.01f, true, true, true, {.015f, 0.f});
    CHECK(tickets.status(1).speedLimit == paced.speedLimit);
    tickets.contacts[0].position.y = -.2f;
    tickets.resolve(.01f, true, true, true);
    CHECK(tickets.status(1).speedLimit > paced.speedLimit && tickets.status(1).speedLimit <= .3f);
    tickets.contacts[1].position.x = .33f;
    tickets.resolve(.01f, true, true, true);
    CHECK(tickets.status(1).holding() && tickets.status(1).speedLimit == 0.f);
    tickets.contacts[1].speed = 0.f;
    for (int i = 0; i < 40; ++i)
        tickets.resolve(.01f, true, true, true);
    CHECK(tickets.status(1).stops == 1 && tickets.status(1).stoppedSeconds > .39f);
    tickets.contacts[0].visible = false;
    tickets.resolve(.01f, true, true, true);
    CHECK(tickets.status(1).rank == 0 && tickets.status(1).speedLimit == 0.f);
    tickets.reset();

    // Track a departure even after the last ticket disappears. A later
    // grant at the same node is a legitimate return, not an intrusion.
    tickets.contacts = {{true, {.11f, .4f}, .05f, approachNorth, .3f, .3f, .13f}};
    tickets.resolve(.01f, true, true, true);
    tickets.contacts[0].request.reset();
    tickets.contacts[0].position = {.11f, -.31f};
    tickets.resolve(.01f, true, true, true);
    CHECK(tickets.zones.empty() && tickets.guards == 1 && tickets.status(0).departure.active());
    CHECK(tickets.status(0).departure.blocks(tickets.contacts[0].position, {0.f, 0.f}));
    tickets.contacts[0].position = {.11f, 0.f};
    tickets.resolve(.01f, true, true, true);
    tickets.resolve(.01f, true, true, true);
    CHECK(tickets.reentries == 1);
    tickets.contacts[0].position = {.11f, -.31f};
    tickets.contacts[0].request = opposite;
    tickets.resolve(.01f, true, true, true);
    CHECK(tickets.status(0).rank == 0 && !tickets.status(0).departure.active());
    tickets.reset();
    CHECK(!tickets.guards && !tickets.reentries);

    // Slow or distant arrivals have more time. Real progress renews
    // the budget. A moving avoidance manoeuvre buys at most one grace.
    tickets.contacts = {{true, {.11f, .32f}, .05f, approachNorth, .5f, .18f, .13f, true},
                        {true, {.7f, -.11f}, .05f, acrossNode, .2f, 0.f, .13f}};
    tickets.resolve(.01f, true, true, true);
    const auto& node = tickets.zones.front();
    const float budget = node.grants.front().timeout;
    CHECK(budget >= 2.5f && budget < 4.f && tickets.idleBudget(node, 1, .7f) > budget);
    tickets.resolve(budget + .01f, true, true, true);
    CHECK(tickets.extensions == 1 && tickets.status(0).rank == 0 && node.grants.front().timeout <= 5.5f);
    tickets.contacts[0].position.y -= .02f;
    tickets.resolve(.01f, true, true, true);
    CHECK(node.grants.front().idle == 0.f && !node.grants.front().extended);
    tickets.resolve(4.f, true, true, true);
    tickets.resolve(1.6f, true, true, true);
    CHECK(tickets.extensions == 2 && tickets.handoffs == 1 && tickets.expired == 1);
    CHECK(node.recovering && tickets.status(1).rank == 0 && tickets.status(0).holding());
    tickets.contacts[1].position = {0.f, 0.f};
    tickets.resolve(12.f, true, true, true);
    CHECK(tickets.status(1).rank == 0 && tickets.expired == 1 && tickets.cleared == 0);
    tickets.contacts[1].position = {-.35f, -.11f};
    tickets.contacts[1].request.reset();
    tickets.resolve(.01f, true, true, true);
    CHECK(!node.recovering && tickets.status(0).rank == 0 && tickets.cleared == 1);
    tickets.reset();

    // Two compatible hulls both stalled. Give just one a clear
    // approach, and prevent immediate rejoining by the other.
    tickets.contacts = {{true, {.11f, .45f}, .05f, approachNorth, .3f},
                        {true, {-.11f, -.45f}, .05f, opposite, .3f}};
    tickets.resolve(.01f, true, true);
    CHECK(tickets.zones.front().grants.size() == 2);
    tickets.resolve(6.f, true, true);
    CHECK(tickets.zones.front().grants.size() == 1 && tickets.handoffs == 1 && tickets.expired == 1);
    const size_t winner = tickets.zones.front().grants.front().id;
    tickets.resolve(.01f, true, true);
    CHECK(tickets.status(winner).rank == 0 && tickets.status(1 - winner).holding());
    tickets.resolve(6.f, true, true);
    CHECK(tickets.status(1 - winner).rank == 0 && tickets.status(winner).holding());
    // Withdrawing the ticket without crossing the exit plane is not
    // a completed passage. A wide turn can clear it outside the circle.
    tickets.contacts[1 - winner].request.reset();
    tickets.resolve(.01f, true, true);
    CHECK(tickets.cleared == 0 && tickets.zones.front().recovering);
    CHECK(winner == 0 && tickets.status(0).rank == 0);
    tickets.contacts[0].position = {.11f, -.34f};
    tickets.contacts[0].request.reset();
    tickets.resolve(.01f, true, true);
    CHECK(tickets.cleared == 1 && tickets.zones.empty());
    tickets.reset();
    CHECK(!tickets.extensions && !tickets.handoffs && !tickets.cleared);

    // One active junction plus a provisional reservation. An incompatible
    // boat at the destination must wait until the owner actually passes.
    graph.corridor();
    CHECK(voyage({-1.1f, .07f}, {1.1f, .07f}, .013f));
    CHECK(sailing.junctions.size() == 2);
    const auto westGate = sailing.junctions.front(), eastGate = sailing.junctions.back();
    CHECK(westGate.outgoingLink == eastGate.incomingLink);
    CHECK(voyage({.31f, 1.f}, {.31f, -1.f}, .013f) && sailing.junctions.size() == 1);
    const auto crossingGate = sailing.junctions.front();
    CHECK(!eastGate.compatible(crossingGate, .03f, .03f));
    const auto coordinate = [&](float dt = .01f) { tickets.resolve(dt, true, true, true, {}, BoatReservations::Horizon::Fixed); };
    const BoatReservations::Contact through{true, {-.58f, .07f}, .03f, westGate, .3f, .2f, .1f, false, eastGate};
    const BoatReservations::Contact local{true, {.31f, .38f}, .03f, crossingGate, .3f, .2f, .1f};
    tickets.contacts = {through, local};
    coordinate();
    CHECK(tickets.booked == 1 && tickets.status(0).reserved && tickets.status(0).rank == 0);
    CHECK(tickets.status(1).deferred && tickets.status(1).holding() && tickets.deferrals == 1);
    tickets.contacts[0].request.reset();
    tickets.contacts[0].position.x = 0.f;
    coordinate();
    CHECK(tickets.status(0).rank == -1 && tickets.status(0).reserved && tickets.status(1).holding());
    tickets.contacts[0].request = eastGate;
    tickets.contacts[0].upcoming.reset();
    tickets.contacts.push_back({true, eastGate.center, .03f, {}});
    coordinate();
    CHECK(tickets.status(0).holding() && tickets.status(0).reserved && tickets.promoted == 0);
    tickets.contacts.pop_back();
    coordinate();
    CHECK(tickets.promoted == 1 && tickets.slots.empty() && tickets.status(0).rank == 0);
    CHECK(tickets.status(1).holding());
    tickets.contacts[0].visible = false;
    coordinate();
    CHECK(tickets.status(1).rank == 0);
    tickets.reset();

    // A real occupant takes priority. A replan and a missed window
    // both free the reserved movement without granting remote entry.
    tickets.contacts = {through, {true, eastGate.center, .03f, {}}};
    coordinate();
    CHECK(tickets.status(0).holding() && tickets.status(0).deferred && tickets.slots.empty());
    tickets.contacts[1].visible = false;
    coordinate();
    CHECK(tickets.slots.size() == 1);
    tickets.contacts[0].upcoming.reset();
    coordinate();
    CHECK(tickets.cancelled == 1 && tickets.slots.empty());
    tickets.reset();
    tickets.contacts = {through, local};
    coordinate();
    tickets.contacts[0].request.reset();
    coordinate(13.f);
    CHECK(tickets.timedOut == 1 && tickets.status(1).rank == 0 && !tickets.status(0).reserved);
    tickets.reset();
    // An unannounced occupant may leave, but cannot take a blocked slot.
    tickets.contacts = {through, {true, eastGate.center, .03f, {}}};
    tickets.contacts[0].position = westGate.center;
    coordinate();
    CHECK(tickets.status(0).rank == 0 && tickets.booked == 0);
    tickets.reset();
    tickets.contacts = {through, local};
    tickets.contacts[0].upcoming->center.x += 3.f;
    coordinate();
    CHECK(!tickets.booked && tickets.status(0).rank == 0 && tickets.status(1).rank == 0);
    tickets.reset();
    tickets.contacts = {through, local};
    coordinate();
    tickets.resolve(.01f, true, true, true);
    CHECK(tickets.cancelled == 1 && tickets.slots.empty() && tickets.status(1).rank == 0);
    tickets.reset();
    // Adaptive scheduling may leave the destination to a local crossing,
    // but that decision never grants remote entry or displaces a live slot.
    const auto adapt = [&](float dt = .01f)
    {
        tickets.resolve(dt, true, true, true, {}, BoatReservations::Horizon::Adaptive);
    };
    tickets.contacts = {through, local};
    adapt();
    CHECK(tickets.booked == 1 && tickets.status(1).holding() && tickets.localPasses == 0);
    tickets.contacts[1].speed = .5f;
    adapt();
    CHECK(tickets.status(1).holding() && tickets.slots.size() == 1);
    tickets.reset();

    auto fast = local;
    fast.position.y = .22f;
    fast.speed = fast.cruise;
    tickets.contacts = {through, fast};
    adapt();
    CHECK(tickets.localPasses == 1 && tickets.booked == 0);
    CHECK(tickets.status(0).rank == 0 && tickets.status(1).rank == 0);
    tickets.contacts[0].position.x = 0.f;
    tickets.contacts[0].request = eastGate;
    tickets.contacts[0].upcoming.reset();
    adapt();
    CHECK(tickets.status(0).waiting() && tickets.status(1).rank == 0);
    tickets.reset();
    tickets.contacts = {fast, through};
    adapt();
    CHECK(tickets.localPasses == 1 && tickets.status(1).rank == 0);
    tickets.reset();

    tickets.contacts = {through, {true, eastGate.center, .03f, {}}};
    tickets.contacts[0].shortExit = true;
    adapt();
    CHECK(tickets.status(0).holding() && !tickets.localPasses);
    tickets.contacts[1].visible = false;
    adapt();
    CHECK(tickets.localPasses == 1 && !tickets.booked && tickets.status(0).rank == 0);
    tickets.reset();

    // A long wait overrides a fresh reservation even at low speed.
    tickets.contacts = {through, local, {true, eastGate.center, .03f, {}}};
    tickets.contacts[0].visible = false;
    adapt(2.f);
    CHECK(tickets.longestWait == 2.f);
    tickets.contacts[0].visible = true;
    tickets.contacts[2].visible = false;
    adapt();
    CHECK(tickets.localPasses == 1 && !tickets.booked && tickets.status(1).rank == 0);
    tickets.reset();
    CHECK(!tickets.adaptive && !tickets.localPasses);

    // A return waypoint near the crossing gets local service. Count a
    // confirmed departure once, not when a ticket is merely cancelled.
    tickets.contacts = {through, local};
    tickets.contacts[1].nearTurn = true;
    adapt(.25f);
    CHECK(tickets.localPasses == 1 && tickets.status(0).localOnly && !tickets.booked);
    tickets.contacts[1].visible = false;
    adapt(.25f);
    CHECK(tickets.status(0).localOnly && !tickets.passages);
    tickets.contacts[0].position.x = 0.f;
    tickets.contacts[0].request.reset();
    adapt(.5f);
    CHECK(!tickets.status(0).localOnly && tickets.passages == 1 && tickets.passagesPerMinute() == 60.);
    tickets.reset();
    CHECK(!tickets.passages && !tickets.longestWait && tickets.passagesPerMinute() == 0.);

    // Roll the single slot forward as a three-junction route advances.
    graph.links.push_back({{true, {1.35f, 0}, {1.85f, 0}, .26f, .02f}, {1.6f, 0}});
    graph.links.push_back({{true, {1.35f, 0}, {1.35f, 1.f}, .26f, .02f}, {1.35f, .5f}});
    CHECK(voyage({-1.1f, .07f}, {1.78f, .07f}, .013f) && sailing.junctions.size() == 3);
    tickets.contacts = {through};
    auto& owner = tickets.contacts.front();
    for (size_t i = 0; i < sailing.junctions.size(); ++i)
    {
        const auto& gate = sailing.junctions[i];
        owner.position = gate.center + vec2(-.24f, .07f);
        owner.request = gate;
        owner.upcoming.reset();
        if (i + 1 < sailing.junctions.size())
            owner.upcoming = sailing.junctions[i + 1];
        coordinate();
        CHECK(tickets.status(0).rank == 0 && tickets.promoted == i);
        CHECK(tickets.slots.size() == size_t(owner.upcoming.has_value()));
        if (owner.upcoming)
            CHECK(tickets.slots.front().target.sameMovement(*owner.upcoming));
    }
    CHECK(tickets.booked == 2 && !tickets.cancelled && !tickets.timedOut);
    tickets.reset();
    graph.intersection();

    // The full Bezier must fit, including a tight bend between samples.
    CHECK(std::abs(BoatFairwayCurve::radius(.1f, .3f) - 1.f / Hulls::Drive::steering) < 1e-5f);
    CHECK(BoatFairwayCurve::radius(.3f, 1.f) == .5f);
    const BoatFairwayCurve straightCurve{{0, 0}, {.2f, 0}, {.8f, 0}, {1, 0}};
    CHECK(straightCurve.fits(10.f));
    const BoatFairwayCurve hairpin{{0, 0}, {1, 0}, {0, .05f}, {1, .05f}};
    CHECK(!hairpin.fits(.3f));

    graph.intersection();
    const vec2 shortStart(.06771f, .30629f), turnGoal(1.27f, .07f);
    CHECK(voyage(shortStart, turnGoal, .013f));
    const float sharp = sailing.peakCurvature;
    graph.turnRadius = .3f;
    CHECK(voyage(shortStart, turnGoal, .013f));
    CHECK(sailing.curves == 1 && sailing.junctions.size() == 1);
    CHECK(sailing.peakCurvature * graph.turnRadius <= 1.f && sharp > 4.f * sailing.peakCurvature);
    const auto smooth = sailing.junctions.front();
    CHECK(smooth.count >= BoatFairwayCurve::segments + 1);
    for (size_t i = 1; i < smooth.count; ++i)
        CHECK(chart.visible(chart.cell(smooth.track[i - 1]), chart.cell(smooth.track[i])));
    CHECK(voyage(turnGoal, shortStart, .013f) && sailing.peakCurvature * graph.turnRadius <= 1.f);
    // Starting the next lap near the junction can leave less than
    // one turning radius of approach. Only that terminal tangent is free.
    CHECK(voyage({.071f, .19f}, turnGoal, .013f));
    CHECK(sailing.curves == 1 && sailing.peakCurvature * graph.turnRadius <= 1.f);
    CHECK(!voyage(shortStart, {.30629f, .07f}, .013f) && sailing.rejected);
    graph.turnRadius = 1.8f;
    CHECK(!voyage(shortStart, turnGoal, .013f) && gates.empty() && sailing.rejected);
    CHECK(voyage({0, 1}, {0, -1}, .013f));

    // The shortest lane has a tight inside offset. Search must take
    // the two gentler links instead of failing after choosing that lane.
    const vec2 top(0, 1), bottom(0, -1), outer(1.5f, 0);
    graph.links = {
        {{true, top, bottom, .26f, .02f}, {-1.5f, 0}},
        {{true, top, outer, .26f, .02f}, {1.5f, 1}},
        {{true, outer, bottom, .26f, .02f}, {1.5f, -1}},
    };
    graph.turnRadius = 0.f;
    CHECK(voyage(top, bottom, .013f) && sailing.links == std::vector<int>{1});
    graph.turnRadius = .65f;
    CHECK(voyage(top, bottom, .013f) && sailing.links == bypass && sailing.rejected);
    CHECK(voyage(bottom, top, .013f) && sailing.links == std::vector<int>{-1});
    graph.turnRadius = 0.f;

    BoatNavigationGrid grid;
    std::vector<vec2> bends;
    const auto island = [](vec2 p) { return std::abs(p.x) > .25f || std::abs(p.y) > .375f; };
    grid.build({-2, -2}, {2, 2}, .0625f, .15f, island);
    CHECK(grid.find({-1, 1}, {1, 1}, bends) && bends.empty() && grid.expanded == 0);
    CHECK(grid.find({-1, 0}, {1, 0}, bends) && !bends.empty() && grid.expanded > 0);
    const auto first = bends;
    auto last = grid.cell({-1, 0});
    for (const auto& p : bends)
    {
        CHECK(grid.visible(last, grid.cell(p)));
        last = grid.cell(p);
    }
    CHECK(grid.visible(last, grid.cell({1, 0})));
    CHECK(grid.find({-1, 0}, {1, 0}, bends) && bends == first);
    CHECK(!grid.find({-1, 0}, {0, 0}, bends) && bends.empty());
    CHECK(!grid.find({-3, 0}, {-1, 0}, bends));
    CHECK(!grid.find({.3125f, 0}, {1, 0}, bends));
    CHECK(grid.find({.3125f, 0}, {1, 0}, bends, true));
    CHECK(!grid.find({0, 0}, {1, 0}, bends, true));

    // A diagonal cannot squeeze through two touching blocked cells, even
    // with a point-sized hull. Smoothing must obey the same restriction.
    grid.build({0, 0}, {1, 1}, 1.f, 0.f, [](vec2 p) { return p.x == p.y; });
    CHECK(!grid.visible({0, 0}, {1, 1}));
    CHECK(!grid.find({0, 0}, {1, 1}, bends));
    const auto channel = [](vec2 p) { return p.x != 0.f || std::abs(p.y) < .25f; };
    grid.build({-2, -2}, {2, 2}, .0625f, .08f, channel);
    CHECK(grid.find({-1, 0}, {1, 0}, bends));
    grid.build({-2, -2}, {2, 2}, .0625f, .25f, channel);
    CHECK(!grid.find({-1, 0}, {1, 0}, bends));
    // The same narrow channel admits the bow but not the broadside.
    BoatHybridPath path;
    Hulls::Box boat{{.32836f, -.00968f}, {1, 0}, {.079f, .225f}};
    grid.build({-2, -2}, {2, 2}, .03125f, length(boat.half),
               [](vec2 p) { return std::abs(p.x - .328f) < .20f; });
    CHECK(!grid.open(grid.cell(boat.center)));
    CHECK(path.fits(grid, {boat.center, boat.right}, boat.half));
    CHECK(!path.fits(grid, {boat.center, {0, 1}}, boat.half));
    CHECK(path.find(grid, boat, {.328f, -.95f}, .36f, .08f, 0.f));
    CHECK(path.samples[1].gear == 1 && path.switches == 0);
    CHECK(path.find(grid, boat, {.328f, .95f}, .36f, .08f, 0.f));
    CHECK(path.samples[1].gear == -1 && path.switches == 0);
    CHECK(!path.find(grid, boat, {1, 0}, .36f, .08f, 0.f) && path.samples.empty());
    CHECK(path.turnRadius(.9f) > path.turnRadius(.36f));

    grid.build({-2, -2}, {2, 2}, .03125f, length(boat.half),
               [](vec2 p) { return std::abs(p.y + .5f) > .05f; });
    CHECK(!path.find(grid, boat, {.328f, -.95f}, .36f, .08f, 0.f));
    CHECK(!path.limited && path.expanded == 0);

    // The bow faces a ledge. Back out before taking the right turn.
    grid.build({-3, -3}, {3, 3}, .03125f, length(boat.half),
               [](vec2 p) { return p.x > .55f || std::abs(p.y + .40f) > .05f; });
    const vec2 goal(.95f, -.8f);
    CHECK(path.find(grid, boat, goal, .36f, .08f, 0.f));
    CHECK(path.switches == 1 && path.samples[1].gear == -1 && path.samples.back().gear == 1);
    CHECK(distance(path.samples.back().pose.center, goal) < .08f);
    for (size_t i = 1; i < path.samples.size(); ++i)
    {
        const auto& a = path.samples[i - 1];
        const auto& b = path.samples[i];
        CHECK(path.fits(grid, b.pose, boat.half));
        CHECK(distance(a.pose.center, b.pose.center) <= .51f * grid.spacing);
        CHECK(distance(a.pose.right, b.pose.right) * path.radius <= b.length - a.length + .0001f);
        CHECK(dot(b.pose.center - a.pose.center, -Hulls::perpendicular(a.pose.right)) * b.gear > 0.f);
    }

    route.add(goal, true);
    pilot.engage(0);
    const Hulls::Drive engine{1.65f, 8.f};
    vec2 speed{};
    float yaw = 0.f;
    bool astern = false, ahead = false;
    for (int i = 0; i < 720 && pilot.active(); ++i)
    {
        constexpr float dt = 1.f / 60.f;
        route.advance(0, boat.center, .08f);
        auto cmd = pilot.step(route, boat.right, speed, {}, yaw, engine.drag, engine.fullSpeed(), .08f, dt, &path);
        const float surge = dot(speed, -Hulls::perpendicular(boat.right));
        astern |= surge < -.05f;
        ahead |= astern && surge > .05f;
        const float previous = yaw;
        boat.center += engine.advance(speed, yaw, {}, boat.right, dt, cmd);
        boat.right = Hulls::turn(boat.right, dt * .5f * (previous + yaw));
    }
    CHECK(astern && ahead && route.next == 1 && pilot.mode == BoatAutopilot::Arrived);
    // Crossing the arrival circle must not complete a reserved berth.
    route.add({.4f, 0}, true);
    route.add({1, 0});
    route.advance(0, {0, 0}, .08f, true);
    route.advance(0, {1, 0}, .08f, true);
    CHECK(route.next == 1 && route.pending() && route.distance == 0.f);

    grid.build({-3, -3}, {3, 3}, .03125f, length(boat.half), [](vec2) { return true; });
    const vec2 berth(1.15f, -1.f);
    for (float heading : {0.f, 90.f, 180.f, 270.f, 359.f})
    {
        boat.center = {.32836f, -.00968f};
        boat.right = {1, 0};
        CHECK(path.find(grid, boat, berth, .36f, .08f, 0.f, heading));
        CHECK(distance(path.samples.back().pose.center, berth) < .0001f);
        CHECK(std::abs(path.headingError(path.samples.back().pose.right)) < .0001f);
        for (size_t i = 1; i < path.samples.size(); ++i)
        {
            const auto& a = path.samples[i - 1];
            const auto& b = path.samples[i];
            CHECK(path.fits(grid, b.pose, boat.half));
            CHECK(distance(a.pose.right, b.pose.right) * path.radius <= b.length - a.length + .0001f);
        }

        pilot.engage(0);
        route.add(berth, true);
        speed = {};
        yaw = 0.f;
        for (int i = 0; i < 1440 && pilot.active(); ++i)
        {
            constexpr float dt = 1.f / 120.f;
            route.advance(0, boat.center, .08f, true);
            auto cmd = pilot.step(route, boat.right, speed, {}, yaw, engine.drag, engine.fullSpeed(), .08f, dt, &path);
            if (pilot.mode == BoatAutopilot::Docked)
                break;
            const float previous = yaw;
            boat.center += engine.advance(speed, yaw, {}, boat.right, dt, cmd);
            boat.right = Hulls::turn(boat.right, dt * .5f * (previous + yaw));
        }
        CHECK(pilot.mode == BoatAutopilot::Docked);
        CHECK(distance(boat.center, berth) <= .05f && length(speed) < .045f);
        CHECK(std::abs(glm::degrees(path.headingError(boat.right))) <= 5.f && std::abs(yaw) < .05f);
    }

    // Already aligned at the berth still requires a sustained low speed.
    CHECK(path.find(grid, boat, boat.center, .36f, .08f, 0.f, 0.f));
    CHECK(path.samples.size() == 1);
    route.add(boat.center, true);
    route.advance(0, boat.center, .08f, true);
    pilot.engage(0);
    for (int i = 0; i < 10; ++i)
        pilot.step(route, boat.right, {.1f, 0}, {}, 0.f, 1.65f, .5f, .08f, .05f, &path);
    CHECK(pilot.active());
    for (int i = 0; i < 6; ++i)
        pilot.step(route, boat.right, {}, {}, 0.f, 1.65f, .5f, .08f, .05f, &path);
    CHECK(pilot.mode == BoatAutopilot::Docked);
    return 0;
}
