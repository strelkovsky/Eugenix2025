#include "Engine/Scene/SceneGraph.h"
#include <glm/gtc/matrix_transform.hpp>
#include <cstdio>

int main()
{
    using namespace glm;
    Eugenix::Scene::SceneGraph graph;
    auto require = [](bool condition, const char* message)
    {
        if (!condition)
            std::fprintf(stderr, "%s\n", message);
        return condition;
    };

    const mat4 identity(1.f);
    if (!require(!graph.add("invalid", 0, identity), "Forward references must be rejected"))
        return 1;

    const auto root = graph.add("root", std::nullopt, translate(identity, vec3(2, 0, 0)));
    const auto pivot = graph.add("pivot", root, scale(identity, vec3(-2, 3, 1)));
    const auto mesh = graph.add("child", pivot, translate(identity, vec3(1, 2, 0)));
    const auto sibling = graph.add("sibling", root, identity);
    if (!root || !pivot || !mesh || !sibling)
        return 1;

    const auto center = [&] { return vec3(graph[*mesh].world[3]); };
    if (!require(graph.update() == 4 && center() == vec3(0, 6, 0), "Incorrect parent-local order") ||
        !require(graph.update() == 0 && graph[*mesh].revision == 1, "Clean nodes updated twice"))
        return 1;

    graph.setLocal(*pivot, translate(identity, vec3(3, 0, 0)));
    if (!require(graph.update() == 2 && graph[*sibling].revision == 1 &&
                 graph[*mesh].revision == 2 && center() == vec3(6, 2, 0),
                 "Child or sibling invalidation is incorrect"))
        return 1;

    graph.setVisible(*pivot, false);
    if (!require(graph.update() == 2 && !graph[*mesh].worldVisible && graph[*sibling].worldVisible,
                 "Visibility did not propagate down the branch"))
        return 1;

    graph.setVisible(*mesh, false);
    graph.setVisible(*pivot, true);
    graph.update();
    if (!require(!graph[*mesh].worldVisible, "A parent must preserve a hidden child's local state"))
        return 1;

    graph.setVisible(*mesh, true);
    graph.setLocal(*root, identity);
    if (!require(graph.update() == 4 && graph[*mesh].worldVisible && center() == vec3(4, 2, 0),
                 "Root motion did not reach all descendants"))
        return 1;

    // Deep hierarchies do not consume the call stack.
    auto parent = mesh;
    for (int i = 0; i < 8192; ++i)
        parent = graph.add("nested", parent, translate(identity, vec3(0, 0, 1)));
    return require(parent && graph.update() == 8192 && graph[*parent].world[3].z == 8192.f,
                   "Incorrect deep hierarchy") ? 0 : 1;
}
