#pragma once

#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <locale>
#include <map>
#include <set>
#include <tuple>
#include "GraphMemoryProfiler.h"

namespace Eugenix::Vulkan
{
    // One immutable, post-balance frame. IDs identify resources only inside a run.
    struct GraphMemoryCapture
    {
        using History = GraphMemoryProfiler;
        using Pool = History::Pool;
        using State = History::State;
        using Block = History::Block;
        using Frame = History::Frame;
        using Path = std::filesystem::path;

        uint64_t session{};
        Frame frame;

        struct Row
        {
            Block a{}, b{};
            size_t before{}, after{};

            int64_t delta() const { return int64_t(b.bytes * after) - int64_t(a.bytes * before); }
            const Block& key() const { return before ? a : b; }
        };

        struct Comparison
        {
            bool identities{};
            std::vector<Row> rows;
        };

        Comparison compare(const GraphMemoryCapture& other) const
        {
            Comparison result{session == other.session};
            // Across runs compare multiplicities, never coincident IDs or heap slots.
            using Key = std::tuple<Pool, uint64_t, VkDeviceSize, State, size_t>;
            std::map<Key, Row> rows;
            const auto collect = [&](const Frame& source, bool first)
            {
                for (const auto& block : *source.blocks)
                {
                    const Key key = result.identities ? Key{block.pool, block.id, 0, State::Active, 0}
                                                      : Key{block.pool, 0, block.bytes, block.state, block.count};
                    auto& row = rows[key];
                    (first ? row.a : row.b) = block;
                    ++(first ? row.before : row.after);
                }
            };
            collect(frame, true);
            collect(other.frame, false);
            for (const auto& [key, row] : rows)
                if (row.before != row.after || (result.identities && row.a != row.b))
                    result.rows.push_back(row);

            std::stable_sort(result.rows.begin(), result.rows.end(), [](const Row& a, const Row& b)
            {
                return std::abs(a.delta()) > std::abs(b.delta());
            });
            return result;
        }

        static const char* state(State value)
        {
            return value == State::Active ? "active" : value == State::Pending ? "pending" : "cached";
        }

        Result<> save(const Path& path) const
        {
            if (!valid())
                return fail(ErrorKind::InvalidState, "Inconsistent graph memory snapshot");
            std::error_code ec;
            if (path.has_parent_path())
                std::filesystem::create_directories(path.parent_path(), ec);
            if (ec)
                return fail(ErrorKind::Asset, "Cannot create memory capture directory");
            std::ofstream out(path, std::ios::noreplace | std::ios::binary);
            if (!out)
                return fail(ErrorKind::Asset, "File exists or cannot be created.");
            out.imbue(std::locale::classic());
            const auto& c = frame.context;
            const auto& s = frame.stats;
            out << "BistroGraphMemory 3\n"
                << "frame " << session << ' ' << frame.number << ' ' << c.width << ' ' << c.height << ' ' << c.slots << '\n'
                << "scene " << c.submission << ' ' << c.shading << ' ' << c.ao << ' ' << c.bloom << ' ' << c.effects << '\n'
                << "memory " << s.limit << ' ' << s.resident.images << ' ' << s.resident.buffers << ' '
                << s.active.images << ' ' << s.active.buffers << ' ' << s.evictions << ' ' << s.freed << ' '
                << frame.added << ' ' << frame.evicted << '\n'
                << "blocks " << frame.blocks->size() << '\n';
            for (const auto& block : *frame.blocks)
            {
                out << (block.pool == Pool::Images ? "image" : "buffer") << ' ' << block.id << ' ' << block.bytes
                    << ' ' << state(block.state) << ' ' << block.slot << ' ' << block.count << ' '
                    << (block.owners ? block.owners->size() : 0) << ' ' << (block.layout ? block.layout->size() : 0) << '\n';
                if (block.layout)
                    for (const auto& region : *block.layout)
                        out << "region " << region.offset << ' ' << region.bytes << ' ' << region.alignment << '\n';
                if (block.owners)
                    for (const auto& b : *block.owners)
                        out << "binding " << b.allocation << ' ' << b.offset << ' ' << b.bytes << ' '
                            << b.first << ' ' << b.last << ' ' << std::quoted(b.name) << ' '
                            << std::quoted(b.beginPass) << ' ' << std::quoted(b.endPass) << '\n';
            }
            if (out.tellp() > maxBytes)
                out.setstate(std::ios::failbit);
            out.close();
            if (!out)
            {
                std::filesystem::remove(path, ec);
                return fail(ErrorKind::Asset, "Failed to write memory snapshot");
            }
            return {};
        }

        static Result<GraphMemoryCapture> load(const Path& path)
        {
            std::error_code ec;
            if (!std::filesystem::is_regular_file(path, ec))
                return fail(ErrorKind::Asset, "Cannot open memory snapshot");
            std::ifstream in(path, std::ios::binary | std::ios::ate);
            if (!in || in.tellg() <= 0 || in.tellg() > maxBytes)
                return fail(ErrorKind::Asset, "Missing, empty or oversized memory snapshot");
            in.seekg(0);
            in.imbue(std::locale::classic());
            std::string word;
            const auto tag = [&](const char* token) { return in >> word && word == token; };
            const auto read = [&](auto& value)
            {
                if (!(in >> word))
                    return false;
                const auto end = word.data() + word.size();
                const auto parsed = std::from_chars(word.data(), end, value);
                return parsed.ec == std::errc{} && parsed.ptr == end;
            };
            const auto invalid = [] { return fail(ErrorKind::Asset, "Malformed or inconsistent memory snapshot"); };
            unsigned version{};
            if (!tag("BistroGraphMemory") || !read(version) || (version < 1 || version > 3))
                return fail(ErrorKind::Asset, "Unsupported memory capture format");

            GraphMemoryCapture capture;
            auto& f = capture.frame;
            auto& c = f.context;
            auto& s = f.stats;
            size_t count{};
            if (!tag("frame") || !read(capture.session) || !read(f.number) || !read(c.width) || !read(c.height) ||
                !read(c.slots) || !tag("scene") || !(in >> c.submission >> c.shading >> c.ao >> c.bloom) ||
                !read(c.effects) || !tag("memory") || !read(s.limit) || !read(s.resident.images) ||
                !read(s.resident.buffers) || !read(s.active.images) || !read(s.active.buffers) ||
                !read(s.evictions) || !read(s.freed) || !read(f.added) || !read(f.evicted) ||
                !tag("blocks") || !read(count) || count > maxBlocks)
                return invalid();

            auto map = std::make_shared<History::Map>();
            for (size_t i = 0; i < count; ++i)
            {
                Block block{};
                if (!(in >> word) || (word != "image" && word != "buffer"))
                    return invalid();
                block.pool = word == "image" ? Pool::Images : Pool::Buffers;
                if (!read(block.id) || !read(block.bytes) || !(in >> word) ||
                    (word != "active" && word != "cached" && word != "pending"))
                    return invalid();
                block.state = word == "active" ? State::Active : word == "cached" ? State::Cached : State::Pending;
                if (!read(block.slot) || !read(block.count))
                    return invalid();
                size_t bindings{}, regions{};
                if (version >= 2 && (!read(bindings) || bindings > maxBindings))
                    return invalid();
                if (version >= 3 && (!read(regions) || regions > maxRegions))
                    return invalid();
                if (regions)
                {
                    auto layout = std::make_shared<GraphHeapLayout>();
                    for (size_t j = 0; j < regions; ++j)
                    {
                        auto& region = layout->emplace_back();
                        if (!tag("region") || !read(region.offset) || !read(region.bytes) || !read(region.alignment))
                            return invalid();
                    }
                    block.layout = std::move(layout);
                }
                if (bindings)
                {
                    auto owners = std::make_shared<History::Bindings>();
                    for (size_t j = 0; j < bindings; ++j)
                    {
                        auto& b = owners->emplace_back();
                        if (!tag("binding") || !read(b.allocation) || !read(b.offset) || !read(b.bytes) ||
                            !read(b.first) || !read(b.last) ||
                            !(in >> std::quoted(b.name) >> std::quoted(b.beginPass) >> std::quoted(b.endPass)))
                            return invalid();
                    }
                    block.owners = std::move(owners);
                }
                map->push_back(std::move(block));
            }
            f.blocks = std::move(map);
            if (!(in >> std::ws).eof() || in.bad() || !capture.valid())
                return invalid();
            return capture;
        }

      private:
        static constexpr size_t maxBlocks = 8192, maxBindings = 128, maxRegions = 1024;
        static constexpr std::streamoff maxBytes = 1024 * 1024;

        static bool validLayout(const Block& block)
        {
            if (!block.layout)
                return true; // Older captures do not contain physical placement information.
            if (block.layout->size() != block.count || block.count > maxRegions)
                return false;
            const bool image = block.pool == Pool::Images;
            VkDeviceSize cursor{};
            for (const auto& region : *block.layout)
            {
                if (!region.bytes || !region.alignment || (region.alignment & (region.alignment - 1)) ||
                    region.offset % region.alignment || (image ? region.offset < cursor : region.offset != 0))
                    return false;
                if (image)
                    cursor = region.offset;
                if (cursor > block.bytes || region.bytes > block.bytes - cursor)
                    return false;
                cursor += region.bytes;
            }
            return image || cursor == block.bytes;
        }

        static bool validOwners(const Block& block)
        {
            if (!block.owners)
                return true; // Version 1 has no attribution.
            if (block.owners->empty() || block.owners->size() > maxBindings)
                return false;
            const auto label = [](const std::string& value)
            {
                return !value.empty() && value.size() <= 96 &&
                       std::ranges::all_of(value, [](unsigned char ch) { return ch >= 32 && ch < 127; });
            };
            // Separate VkDeviceMemory allocations can each start at offset zero.
            std::map<size_t, VkDeviceSize> ends;
            for (const auto& b : *block.owners)
            {
                if (b.allocation >= (block.pool == Pool::Images ? 1 : block.count) ||
                    !b.bytes || b.offset > block.bytes || b.bytes > block.bytes - b.offset ||
                    b.first > b.last || b.last >= UINT32_MAX ||
                    !label(b.name) || !label(b.beginPass) || !label(b.endPass))
                    return false;
                if (block.layout)
                {
                    if (block.pool == Pool::Images)
                    {
                        const auto it = std::ranges::lower_bound(*block.layout, b.offset, {}, &GraphHeapRegion::offset);
                        if (it == block.layout->end() || it->offset != b.offset || b.bytes > it->bytes)
                            return false;
                    }
                    else if (b.offset + b.bytes > (*block.layout)[b.allocation].bytes)
                        return false;
                }
                auto& end = ends[b.allocation];
                end = std::max(end, b.offset + b.bytes);
            }
            auto remaining = block.bytes;
            for (const auto& [allocation, end] : ends)
            {
                if (end > remaining)
                    return false;
                remaining -= end;
            }
            return true;
        }

        bool valid() const
        {
            const auto& c = frame.context;
            if (!session || !frame.number || !c.width || !c.height || !c.slots || c.effects > 31 ||
                !frame.blocks || frame.blocks->size() > maxBlocks)
                return false;
            for (const auto* token : {&c.submission, &c.shading, &c.ao, &c.bloom})
                if (token->empty() || token->size() > 32 ||
                    token->find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") != std::string::npos)
                    return false;

            GraphMemoryManager::Usage resident{}, active{};
            std::set<std::pair<Pool, uint64_t>> ids, slots;
            for (const auto& block : *frame.blocks)
            {
                const bool image = block.pool == Pool::Images;
                const bool used = block.state == State::Active;
                if ((!image && block.pool != Pool::Buffers) || !block.id || !block.count || !block.bytes ||
                    block.bytes > INT64_MAX - resident.total() || !ids.emplace(block.pool, block.id).second ||
                    !validLayout(block) || !validOwners(block))
                    return false;
                if (image ? (!block.slot || block.slot == SIZE_MAX) :
                            (block.state == State::Pending || (used ? block.slot >= c.slots : block.slot != SIZE_MAX)))
                    return false;
                if (block.slot != SIZE_MAX && !slots.emplace(block.pool, block.slot).second)
                    return false;
                (image ? resident.images : resident.buffers) += block.bytes;
                if (used)
                    (image ? active.images : active.buffers) += block.bytes;
            }
            return resident == frame.stats.resident && active == frame.stats.active &&
                   frame.added <= resident.total() && frame.evicted <= frame.stats.freed;
        }
    };
} // namespace Eugenix::Vulkan
