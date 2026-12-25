#include "BufferDecode.h"
#include <cstdio>

using namespace Eugenix::Vulkan::BufferView;

#define CHECK(expression) do { if (!(expression)) { std::printf("Failed line %d: %s\n", __LINE__, #expression); return 1; } } while (false)

template<class T>
Bytes bytes(const T& value)
{
    return {reinterpret_cast<const unsigned char*>(&value), sizeof(value)};
}

int main()
{
    const uint16_t indices[] = {99, 2, 1, 0};
    const uint32_t indices32[] = {4, 70000, 123};
    const float vertices[] = {0, 0, 0, 0,  1, 2, 3, 0,  4, 5, 6, 0};
    const uint32_t instances[] = {0, 10, 20, 30};
    Mesh mesh;
    mesh.streams = {{"Indices", Role::Index, 0, 0, 0, bytes(indices)},
                    {"Vertices", Role::Vertex, 1, 0, 0, bytes(vertices)},
                    {"Instances", Role::Vertex, 2, 0, 0, bytes(instances)}};
    mesh.bindings = {{1, 16, VK_VERTEX_INPUT_RATE_VERTEX}, {2, 4, VK_VERTEX_INPUT_RATE_INSTANCE}};
    mesh.attributes = {{0, 1, VK_FORMAT_R32G32B32_SFLOAT, 0}, {1, 2, VK_FORMAT_R32_UINT, 0}};
    mesh.indexType = VK_INDEX_TYPE_UINT16;
    Command indexed{Kind::Indexed, 3, 2, 1, 2, -1};
    CHECK(mesh.vertex(indexed, 0) == 1 && mesh.vertex(indexed, 1) == 0);
    CHECK(!mesh.vertex(indexed, 2) && !mesh.vertex(indexed, 3));
    CHECK(mesh.position(mesh.attributes[0], 1) == glm::vec3(1, 2, 3));
    CHECK(mesh.attribute(mesh.attributes[1], 0, indexed.firstInstance).data.x == 20.);
    CHECK(!mesh.position(mesh.attributes[0], 3));
    mesh.streams[0].bytes = bytes(indices32);
    mesh.indexType = VK_INDEX_TYPE_UINT32;
    CHECK(mesh.vertex(indexed, 0) == 69999 && !mesh.index(3));
    CHECK(!mesh.index(SIZE_MAX));
    CHECK(mesh.vertex({Kind::Draw, 4, 1, 2}, 1) == 3);
    CHECK(!mesh.vertex({Kind::Draw, 4, 1, UINT32_MAX}, 1));

    struct Padded
    {
        VkDrawIndexedIndirectCommand command;
        uint32_t padding;
    };
    const Padded args[] = {{{6, 2, 4, -2, 8}, 0}, {{9, 3, 7, 42, 0}, 0}};
    uint32_t count = 1;
    mesh.streams.push_back({"Commands", Role::Arguments, 0, 0, 0, bytes(args)});
    mesh.streams.push_back({"Counter", Role::Counter, 0, 0, 0, bytes(count)});
    mesh.source = {.kind = Kind::Count, .count = 3, .stride = sizeof(Padded)};
    CHECK(mesh.drawCount() == 1 && !mesh.draw(1));
    auto first = mesh.draw(0);
    CHECK(first && first->count == 6 && first->first == 4 && first->instances == 2);
    CHECK(first->base == -2 && first->firstInstance == 8);
    count = 100;
    CHECK(mesh.drawCount() == 2 && mesh.draw(1)->base == 42);
    mesh.source.count = 1;
    CHECK(mesh.drawCount() == 1);
    count = 0;
    CHECK(!mesh.drawCount());
    mesh.source.kind = Kind::Indirect;
    CHECK(mesh.drawCount() == 1);
    const VkDrawMeshTasksIndirectCommandEXT groups{123, 4, 2};
    mesh.streams[3].bytes = bytes(groups);
    mesh.source = {.kind = Kind::Mesh, .count = 1, .stride = sizeof(groups)};
    CHECK(mesh.draw(0)->groups.width == 123 && mesh.draw(0)->groups.height == 4);

    CHECK(!records(bytes(vertices), SIZE_MAX, 16, 4) && !records(bytes(vertices), 0, 0, 4));
    CHECK(!decode(bytes(indices), 7, VK_FORMAT_R16_UINT).components);
    CHECK(!decode(bytes(indices), SIZE_MAX, VK_FORMAT_R32_SFLOAT).components);
    CHECK(!decode(bytes(indices), 0, VK_FORMAT_UNDEFINED).components);
    const uint32_t color = 0xff0000ff;
    CHECK(decode(bytes(color), 0, VK_FORMAT_R8G8B8A8_UNORM).data == glm::dvec4(1, 0, 0, 1));
    const uint32_t halves = glm::packHalf2x16({-1.f, 2.f});
    CHECK(decode(bytes(halves), 0, VK_FORMAT_R16G16_SFLOAT).data == glm::dvec4(-1, 2, 0, 0));
    return 0;
}
