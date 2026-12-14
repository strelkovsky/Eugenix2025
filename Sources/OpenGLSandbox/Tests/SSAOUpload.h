#pragma once

#include "SandboxCommon/Imaging/SSAO.h"
#include "Render/OpenGL/ShaderProgram.h"
#include <string>

namespace Eugenix::Tutorial
{
    template <std::size_t Count>
    void UploadSSAOKernel(const Render::OpenGL::ShaderProgram& program, const Sampling::SSAOKernel<Count>& kernel)
    {
        for (std::size_t i = 0; i < Count; ++i)
            program.SetUniform("kernel[" + std::to_string(i) + "]", glm::vec3(kernel[i]));
    }
} // namespace Eugenix::Tutorial
