#pragma once

#include "Engine/Render/Sampling.h"

namespace Eugenix::Sandbox::SSAO
{
    inline Sampling::SSAOKernel<32> CreateKernel()
    {
        std::mt19937 random(45);
        return Sampling::GenerateSSAOKernel<32>(random);
    }

    struct KernelAndNoise
    {
        Sampling::SSAOKernel<64> kernel;
        Imaging::ImageData noise;
    };

    inline KernelAndNoise CreateKernelAndNoise()
    {
        // OGLDev 62 continues the same random sequence for the rotation texture.
        std::mt19937 random(62);
        auto kernel = Sampling::GenerateSSAOKernel<64>(random);
        return {kernel, Sampling::GenerateSSAONoise<4>(random)};
    }
} // namespace Eugenix::Sandbox::SSAO
