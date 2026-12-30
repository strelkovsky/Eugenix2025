#include "../RegisterSample.h"
#include "../../Original/Loaders.h"
#include "../../Original/Primitives.h"
#include "../../Original/SceneSystem.h"
#include "../../Original/ShaderEnv.h"

namespace Eugenix::Vulkan::Runner::Groups
{
    using namespace Tutorial;
    using Browser::Topic;

    Entries Original()
    {
        static constexpr TestEntry entries[] = {
            sample<Tutorial::Original::TriangleApp>("gl1", "TriangleApp",
                Browser::Original, Topic::Basics, "Triangle"),
            sample<Tutorial::Original::SquareApp<false>>("gl2", "SquareApp",
                Browser::Original, Topic::Basics, "Square"),
            sample<Tutorial::Original::PrimitiveScene<Original::SceneKind::Camera>>("gl3", "SimpleCameraApp",
                Browser::Original, Topic::Basics, "Simple camera"),
            sample<Tutorial::Original::PrimitiveScene<Original::SceneKind::Texture>>("gl4", "TextureApp",
                Browser::Original, Topic::Materials, "Texture mapping"),
            sample<Tutorial::Original::LoaderApp<true>>("gl5", "TinyObjLoader",
                Browser::Original, Topic::Geometry, "TinyObj model loader"),
            sample<Tutorial::Original::LoaderApp<false>>("6", "AssimpLoader",
                Browser::Original, Topic::Geometry, "Assimp model loader"),
            sample<Tutorial::Original::SceneSystemApp>("7", "SceneSystem",
                Browser::Original, Topic::Scenes, "Scene system"),
            sample<Tutorial::Original::PrimitiveScene<Original::SceneKind::Skybox>>("8", "Skybox",
                Browser::Original, Topic::Scenes, "Skybox"),
            sample<Tutorial::Original::SquareApp<true>>("9", "BinaryShadersSquad",
                Browser::Original, Topic::Basics, "Shader binaries"),
            sample<Tutorial::Original::PrimitiveScene<Original::SceneKind::Sandbox>>("10", "MainSandbox",
                Browser::Original, Topic::Scenes, "Main sandbox"),
            sample<Tutorial::Original::ShaderEnvApp>("11", "ShaderEnv",
                Browser::Original, Topic::Materials, "Shader environment"),
            sample<Tutorial::Original::PrimitiveScene<Original::SceneKind::Uniforms>>("12", "UBOTestApp",
                Browser::Original, Topic::Basics, "Uniform buffers"),
        };
        return entries;
    }
} // namespace Eugenix::Vulkan::Runner::Groups
