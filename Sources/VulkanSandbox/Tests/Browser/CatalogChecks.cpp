#include "Catalog.h"

#include <cstdio>
#include <cstring>

using namespace Eugenix::Vulkan::Browser;

#define CHECK(expression) \
    if (!(expression)) \
    { \
        std::fprintf(stderr, "Check failed at line %d: %s\n", __LINE__, #expression); \
        return 1; \
    }

int main()
{
    constexpr TestEntry samples[] = {
        {"41", "OGLDev 31 - PN triangles", nullptr, true, OGLDev, Topic::Geometry, "PN triangles"},
        {"31", "OGLDev skeletal animation", nullptr, true, OGLDev, Topic::Animation, "Skeletal animation"},
        {"gl1", "TriangleApp", nullptr, true, Original, Topic::Basics, "Triangle"},
        {"1", "Clear", nullptr, false, Basics, Topic::Basics, "Clear color"},
        {"81", "GfxBenchmark - Bistro", nullptr, true, Tools, Topic::Scenes, "Bistro benchmark"},
    };
    Catalog catalog(samples);
    CHECK(catalog.results().size() == 5 && catalog.results().front()->key == "81");
    CHECK(previewSlot("gl1") == 0 && previewSlot("gl5") == 4 && previewSlot("1") == 5);
    CHECK(previewSlot("82") == 86 && previewSlot("gl6") == -1 && previewSlot("1a") == -1);
    strcpy_s(catalog.search, "31");
    CHECK(catalog.results().size() == 2 && catalog.results().front()->key == "31");
    strcpy_s(catalog.search, "GL1");
    CHECK(catalog.results().size() == 1 && catalog.results().front()->key == "gl1");
    strcpy_s(catalog.search, "TRIANGLE");
    CHECK(catalog.results().size() == 2);
    catalog.collection = OGLDev;
    CHECK(catalog.results().size() == 1);
    catalog.topic = int(Topic::Animation);
    CHECK(catalog.results().empty());
    catalog.search[0] = 0;
    CHECK(catalog.results().size() == 1 && catalog.results().front()->key == "31");

    const auto path = std::filesystem::path("BrowserChecks") / "favorites.txt";
    CHECK(catalog.toggle(samples[1], path));
    Catalog other(samples);
    other.load(path);
    other.collection = Favorites;
    CHECK(other.results().size() == 1 && other.results().front()->key == "31");
    CHECK(other.toggle(samples[1], path));
    CHECK(other.results().empty());
    return 0;
}
