#pragma once

#include <algorithm>
#include <array>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Eugenix::Vulkan
{
    class VulkanSampleApp;
    struct SampleOptions;

    namespace Browser
    {
        inline constexpr const char* collections[] = {
            "All samples", "Favorites", "Vulkan basics", "Original", "LearnOpenGL", "OGLDev", "Tools & demos"};
        inline constexpr const char* topics[] = {
            "All techniques", "Basics", "Geometry", "Materials", "Lighting", "Shadows", "Post-processing",
            "Animation", "Compute", "Scenes", "Games", "Diagnostics"};

        enum Collection { All, Favorites, Basics, Original, LearnOpenGL, OGLDev, Tools };
        enum class Topic { All, Basics, Geometry, Materials, Lighting, Shadows, Post, Animation, Compute, Scenes, Games, Diagnostics };

        struct Workgroup
        {
            unsigned x{}, y{};
        };

        struct TestEntry
        {
            std::string_view key;
            const char* title;
            std::shared_ptr<VulkanSampleApp> (*make)(const char*, int, const SampleOptions&);
            bool tutorial;
            Collection collection;
            Topic topic;
            const char* label;
            std::array<Workgroup, 2> compute{}; // Mandatory local sizes, independent of the UI category.
        };

        // Keep this mapping independent of the order of registrations.
        inline int previewSlot(std::string_view key)
        {
            const bool gl = key.starts_with("gl");
            if (gl)
                key.remove_prefix(2);
            int number{};
            const auto [end, error] = std::from_chars(key.data(), key.data() + key.size(), number);
            if (error != std::errc{} || end != key.data() + key.size() || number < 1 ||
                number > (gl ? 5 : 9999))
                return -1;
            return gl ? number - 1 : number + 4;
        }

        inline std::string lower(std::string text)
        {
            for (char& ch : text)
                if (ch >= 'A' && ch <= 'Z')
                    ch += 'a' - 'A';
            return text;
        }

        struct Catalog
        {
            explicit Catalog(std::span<const TestEntry> entries) : tests(entries)
            {
                for (const auto& test : tests)
                {
                    featuredOrder.push_back(&test);
                    keywords.push_back(lower(std::string(test.title) + " " + test.label + " " +
                                             collections[test.collection] + " " + topics[int(test.topic)]));
                }
                static constexpr std::string_view featured[] = {"81", "69", "31", "77", "41", "63"};
                auto rank = [](auto item) { return std::ranges::find(featured, item->key); };
                std::ranges::stable_sort(featuredOrder, {}, rank);
            }

            std::span<const TestEntry> tests;
            std::vector<const TestEntry*> featuredOrder;
            std::vector<std::string> keywords;
            std::set<std::string, std::less<>> favorites;
            Collection collection = All;
            int topic{};
            char search[96]{};
            float scroll{};
            std::string message;

            bool favorite(const TestEntry& test) const { return favorites.contains(test.key); }

            void load(const std::filesystem::path& path)
            {
                std::ifstream input(path);
                for (std::string key; input >> key;)
                    if (std::ranges::find(tests, key, &TestEntry::key) != tests.end())
                        favorites.insert(key);
            }

            bool toggle(const TestEntry& test, const std::filesystem::path& path)
            {
                const std::string key(test.key);
                if (!favorites.erase(key))
                    favorites.insert(key);
                if (path.empty())
                    return false;
                std::error_code ec;
                std::filesystem::create_directories(path.parent_path(), ec);
                if (ec)
                    return false;
                std::ofstream output(path);
                for (const auto& item : favorites)
                    output << item << '\n';
                output.close();
                return output.good();
            }

            std::vector<const TestEntry*> results() const
            {
                if (!search[0] && collection == All && !topic)
                    return featuredOrder;
                const auto query = lower(search);
                std::vector<const TestEntry*> matches;
                for (size_t i = 0; i < tests.size(); ++i)
                {
                    const auto& test = tests[i];
                    if (collection == Favorites ? !favorite(test) : collection != All && collection != test.collection)
                        continue;
                    if (topic && topic != int(test.topic))
                        continue;
                    if (query.empty() || test.key == query || keywords[i].contains(query))
                        matches.push_back(&test);
                }

                // Show exact runner IDs before lessons whose original number happens to match.
                if (!query.empty())
                    std::stable_partition(matches.begin(), matches.end(), [&](auto item) { return item->key == query; });
                return matches;
            }
        };
    } // namespace Browser
} // namespace Eugenix::Vulkan
