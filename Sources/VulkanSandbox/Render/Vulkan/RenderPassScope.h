#pragma once

#include "RenderPass.h"
#include <initializer_list>
#include <utility>

namespace Eugenix::Vulkan
{
    // One owner per recording. Attachments are borrowed only during beginTargets().
    template <class Recorder> class RenderPassScope
    {
      public:
        explicit RenderPassScope(Recorder& recorder) : _recorder(recorder) {}
        RenderPassScope(const RenderPassScope&) = delete;
        RenderPassScope& operator=(const RenderPassScope&) = delete;

        ~RenderPassScope() { finish(); }

        [[nodiscard]] Status begin(std::initializer_list<Texture*> colors, Texture* depth = nullptr,
                                   bool load = false, bool prepared = false)
        {
            return beginTargets({.colors = colors, .depth = depth, .clear = _recorder.background, .load = load},
                                {}, prepared);
        }

        [[nodiscard]] Status beginTargets(const RenderTargets& targets, std::span<Texture* const> inputs = {},
                                          bool prepared = false)
        {
            if (_active)
                return fail(ErrorKind::InvalidState, "Render pass scope already active");

            EX_TRY(_recorder.beginTargets(targets, inputs, prepared));
            _active = true;
            return {};
        }

        // End before a barrier, sampling, or the next pass in the same lexical scope.
        void finish()
        {
            if (std::exchange(_active, false))
                _recorder.end();
        }

      private:
        Recorder& _recorder;
        bool _active{};
    };
}
