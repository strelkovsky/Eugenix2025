// Lazily allocated pages follow the same frame rotation as other writable buffers.
// A second flush in the same frame must not overwrite previously recorded draws.
std::vector<Buffer*> debugPages;
size_t debugCursor{};

Status drawDebug(DebugDraw& lines, const mat4& viewProjection, bool fourViews = false)
{
    if (!lines.LineCount())
        return {};

    const auto previous = rendering.viewport();
    using Point = DebugDraw::Vertex;
    constexpr size_t pageVertices = 16384;
    Program program{"DebugDraw.vert", "DebugDraw.frag"};
    program.topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
    program.depthWrite = false;
    program.compare = VK_COMPARE_OP_LESS_OR_EQUAL;
    program.vertexLayout.strides[0] = sizeof(Point);
    program.vertexLayout.attributes = {{0, 3, offsetof(Point, position), 0},
                                       {1, 3, offsetof(Point, color), 0}};

    for (auto mode : {DebugDraw::Depth::Tested, DebugDraw::Depth::Overlay})
    {
        auto points = lines.Vertices(mode);
        if (points.empty())
            continue;
        program.useDepth = mode == DebugDraw::Depth::Tested;
        EX_TRY(bindProgram(program));
        push({viewProjection});

        while (!points.empty())
        {
            const size_t page = debugCursor / pageVertices;
            if (page == debugPages.size())
            {
                Buffer* buffer{};
                EX_ASSIGN(buffer, frameStorage(pageVertices * sizeof(Point)));
                debugPages.push_back(buffer);
            }
            const size_t first = debugCursor % pageVertices;
            const size_t count = std::min(pageVertices - first, points.size());
            const VkDeviceSize offset = first * sizeof(Point);
            auto* buffer = debugPages[page];
            EX_TRY(buffer->write(points.data(), count * sizeof(Point), offset));
            _encoder.bindVertex(0, buffer->handle(), offset);
            // Reuse the same uploaded vertices in each tile of the G-buffer preview.
            for (int i = 0; i < (fourViews ? 4 : 1); ++i)
            {
                if (fourViews)
                {
                    const float w = previous.width * .5f, h = previous.height * .5f;
                    const VkViewport tile{previous.x + (i % 2) * w, previous.y + (i / 2) * h, w, h,
                                          previous.minDepth, previous.maxDepth};
                    EX_TRY(rendering.setViewport(tile));
                }
                _encoder.draw(uint32_t(count));
            }
            debugCursor += count;
            points = points.subspan(count);
        }
    }
    if (fourViews)
        EX_TRY(rendering.setViewport(previous));
    lines.Clear();
    return {};
}
