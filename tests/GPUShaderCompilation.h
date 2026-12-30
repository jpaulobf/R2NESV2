#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "Window/ShaderProgram.h"

// Exercise the GPPU compiler in Windows CI even without a D3D12 display.
inline void checkGPUShaderCompilation(const std::filesystem::path &preset)
{
    using namespace R2NES::Core;
    std::vector<ShaderPass> passes;
    std::filesystem::path lookup;
    ShaderProgram::Parameters parameters;
    ShaderProgram::load(preset, passes, lookup, parameters);
    for (size_t i = 0; i < passes.size(); ++i)
    {
        const auto code = ShaderProgram::compile(passes[i], parameters, true);
        if (code.vertex.empty() || code.pixel.empty() || code.previousDistance > i + 1)
            throw std::runtime_error("Invalid D3D12 shader pass: " + passes[i].source.string());
    }
}