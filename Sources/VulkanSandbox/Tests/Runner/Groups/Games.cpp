#include "../RegisterSample.h"
#include "../../Original/Isometric.h"
#include "../../Original/Match2.h"
#include "../../Original/SpidexEngine.h"
#include "../../Original/TicTacToe.h"
#include "../../GameApp.h"

namespace Eugenix::Vulkan::Runner::Groups
{
    using namespace Tutorial;
    using Browser::Topic;

    static std::shared_ptr<VulkanSampleApp> createGame(const char* title, int frames, const SampleOptions& options)
    {
        return std::make_shared<GameApp>(title, frames, options.gameShadows);
    }

    Entries Games()
    {
        static constexpr TestEntry entries[] = {
            sample<Tutorial::Original::TicTacToeApp>("50", "TicTacToe",
                Browser::Original, Topic::Games, "Tic-tac-toe"),
            sample<Tutorial::Original::Match2App>("51", "Match2",
                Browser::Original, Topic::Games, "Match 2"),
            sample<Tutorial::Original::IsometricApp>("52", "Isometric",
                Browser::Original, Topic::Scenes, "Isometric scene"),
            sample<Tutorial::Original::SpidexEngineApp>("71", "SpidexEngineApp",
                Browser::Original, Topic::Games, "Spidex Engine"),
            sample<GameApp, createGame>("85", "Game",
                Browser::Original, Topic::Games, "Pulse range"),
        };
        return entries;
    }
} // namespace Eugenix::Vulkan::Runner::Groups
