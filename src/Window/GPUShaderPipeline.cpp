#ifdef _WIN32
#include "GPUShaderPipeline.h"
#include "ShaderProgram.h"
#include <cstring>

namespace R2NES::Core
{
    namespace
    {
        template <class T>
        T *checked(T *resource)
        {
            if (!resource)
                throw std::runtime_error(SDL_GetError());
            return resource;
        }

        SDL_GPUTextureFormat format(const ShaderPass &pass)
        {
            return pass.floatingPoint ? SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT
                   : pass.srgb        ? SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB
                                      : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        }
    }

    GPUShaderPipeline::~GPUShaderPipeline()
    {
        clearTargets();
        for (auto &program : programs)
            SDL_ReleaseGPUGraphicsPipeline(device, program.pipeline);
        if (lookup)
            SDL_ReleaseGPUTexture(device, lookup);
        if (vertices)
            SDL_ReleaseGPUBuffer(device, vertices);
        for (auto *sampler : samplers)
            if (sampler)
                SDL_ReleaseGPUSampler(device, sampler);
    }

    void GPUShaderPipeline::clearTargets()
    {
        if (view)
            SDL_DestroyTexture(view);
        view = nullptr;
        for (auto *target : targets)
            SDL_ReleaseGPUTexture(device, target);
        targets.clear();
        if (crop)
            SDL_ReleaseGPUTexture(device, crop);
        crop = nullptr;
        if (encoded)
            SDL_ReleaseGPUTexture(device, encoded);
        encoded = nullptr;
    }

    SDL_GPUTexture *GPUShaderPipeline::texture(ShaderPassSize size, SDL_GPUTextureFormat fmt, bool target)
    {
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = fmt;
        info.width = size.width;
        info.height = size.height;
        info.layer_count_or_depth = info.num_levels = 1;
        info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
        if (target)
            info.usage |= SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
        return checked(SDL_CreateGPUTexture(device, &info));
    }

    void GPUShaderPipeline::initialize(const std::filesystem::path &preset)
    {
        using namespace ShaderProgram;
        std::filesystem::path lut;
        Parameters parameters;
        load(preset, passes, lut, parameters);
        programs.reserve(passes.size());
        for (const auto &pass : passes)
        {
            const auto code = compile(pass, parameters, true);
            if (code.previousDistance > programs.size() + 1)
                throw std::runtime_error("Previous shader pass is unavailable");

            auto shader = [&](const std::vector<uint8_t> &bytes, SDL_GPUShaderStage stage)
            {
                SDL_GPUShaderCreateInfo info{};
                info.code = bytes.data();
                info.code_size = bytes.size();
                info.format = SDL_GPU_SHADERFORMAT_DXBC;
                info.stage = stage;
                info.entrypoint = stage == SDL_GPU_SHADERSTAGE_VERTEX ? "main_vertex" : "main_fragment";
                info.num_samplers = stage == SDL_GPU_SHADERSTAGE_VERTEX ? 0 : 2;
                info.num_uniform_buffers = 2;
                auto release = [this](SDL_GPUShader *s)
                { SDL_ReleaseGPUShader(device, s); };
                return std::unique_ptr<SDL_GPUShader, decltype(release)>(checked(SDL_CreateGPUShader(device, &info)), release);
            };
            auto vs = shader(code.vertex, SDL_GPU_SHADERSTAGE_VERTEX);
            auto ps = shader(code.pixel, SDL_GPU_SHADERSTAGE_FRAGMENT);
            SDL_GPUVertexBufferDescription buffer{0, sizeof(Vertex), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
            SDL_GPUVertexAttribute attributes[] = {
                {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(Vertex, uv)},
                {1, 0, code.legacy ? SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4 : SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2,
                 Uint32(code.legacy ? offsetof(Vertex, color) : offsetof(Vertex, unused))},
                {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(Vertex, position)}};
            SDL_GPUColorTargetDescription color{};
            color.format = format(pass);
            SDL_GPUGraphicsPipelineCreateInfo info{};
            info.vertex_shader = vs.get();
            info.fragment_shader = ps.get();
            info.vertex_input_state = {&buffer, 1, attributes, 3};
            info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP;
            info.target_info.color_target_descriptions = &color;
            info.target_info.num_color_targets = 1;
            programs.push_back({checked(SDL_CreateGPUGraphicsPipeline(device, &info)), code.previousDistance,
                                pass.linear && !code.explicitPointSampling});
        }

        for (int i = 0; i < 2; ++i)
        {
            SDL_GPUSamplerCreateInfo info{};
            info.min_filter = info.mag_filter = i ? SDL_GPU_FILTER_LINEAR : SDL_GPU_FILTER_NEAREST;
            info.address_mode_u = info.address_mode_v = info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
            samplers[i] = checked(SDL_CreateGPUSampler(device, &info));
        }

        // O quad e a LUT são enviados apenas na seleção do preset.
        unsigned width = 0, height = 0;
        std::vector<uint8_t> rgba;
        if (!lut.empty())
        {
            rgba = readLookup(lut, width, height);
            lookup = texture({int(width), int(height)}, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, false);
        }
        SDL_GPUBufferCreateInfo buffer{SDL_GPU_BUFFERUSAGE_VERTEX, sizeof(quad), 0};
        vertices = checked(SDL_CreateGPUBuffer(device, &buffer));
        SDL_GPUTransferBufferCreateInfo transfer{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, Uint32(512 + rgba.size()), 0};
        auto release = [this](SDL_GPUTransferBuffer *b)
        { SDL_ReleaseGPUTransferBuffer(device, b); };
        std::unique_ptr<SDL_GPUTransferBuffer, decltype(release)> upload(
            checked(SDL_CreateGPUTransferBuffer(device, &transfer)), release);
        auto *data = static_cast<Uint8 *>(checked(SDL_MapGPUTransferBuffer(device, upload.get(), false)));
        std::memcpy(data, quad, sizeof(quad));
        if (lookup)
            std::memcpy(data + 512, rgba.data(), rgba.size());
        SDL_UnmapGPUTransferBuffer(device, upload.get());
        auto *cmd = checked(SDL_AcquireGPUCommandBuffer(device));
        auto *copy = SDL_BeginGPUCopyPass(cmd);
        SDL_GPUTransferBufferLocation src{upload.get(), 0};
        SDL_GPUBufferRegion dst{vertices, 0, sizeof(quad)};
        SDL_UploadToGPUBuffer(copy, &src, &dst, false);
        if (lookup)
        {
            SDL_GPUTextureTransferInfo from{upload.get(), 512, width, height};
            SDL_GPUTextureRegion to{lookup, 0, 0, 0, 0, 0, width, height, 1};
            SDL_UploadToGPUTexture(copy, &from, &to, false);
        }
        SDL_EndGPUCopyPass(copy);
        if (!SDL_SubmitGPUCommandBuffer(cmd))
            throw std::runtime_error(SDL_GetError());
    }

    SDL_Texture *GPUShaderPipeline::render(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *input,
                                           SDL_Rect src, ShaderPassSize viewport)
    {
        const ShaderPassSize source{src.w, src.h};
        if (!view || src.w != cached.width || src.h != cached.height ||
            viewport.width != sizes.back().width || viewport.height != sizes.back().height)
        {
            clearTargets();
            std::string error;
            if (!planShaderPasses(passes, source, viewport, sizes, error))
                throw std::runtime_error(error);
            if (sizes.back().width != viewport.width || sizes.back().height != viewport.height || passes.back().floatingPoint)
                throw std::runtime_error("Invalid final shader pass");
            constexpr auto rgba = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
            if (src.w != 256 || src.h != 240)
                crop = texture(source, rgba, false);
            targets.reserve(passes.size());
            for (size_t i = 0; i < passes.size(); ++i)
                targets.push_back(texture(sizes[i], format(passes[i]), true));
            // Preserve os bytes sRGB ao apresentar, sem uma segunda conversão.
            if (passes.back().srgb)
                encoded = texture(viewport, rgba, false);
            view = checked(createGPUView(renderer, encoded ? encoded : targets.back(), viewport.width, viewport.height));
            cached = source;
        }

        auto copyRegion = [&](SDL_GPUTexture *from, SDL_GPUTexture *to, int x, int y, ShaderPassSize size)
        {
            SDL_GPUTextureLocation a{from, 0, 0, Uint32(x), Uint32(y), 0}, b{to};
            auto *copy = SDL_BeginGPUCopyPass(cmd);
            SDL_CopyGPUTextureToTexture(copy, &a, &b, size.width, size.height, 1, false);
            SDL_EndGPUCopyPass(copy);
        };
        if (crop)
        {
            copyRegion(input, crop, src.x, src.y, source);
            input = crop;
        }
        SDL_GPUBufferBinding vertex{vertices, 0};
        for (size_t i = 0; i < passes.size(); ++i)
        {
            const auto &program = programs[i];
            const unsigned distance = program.distance;
            const bool original = !distance || distance == i + 1;
            const auto prev = original ? source : sizes[i - distance];
            const float previous[] = {float(prev.width), float(prev.height), 0, 0};
            const auto in = i ? sizes[i - 1] : source;
            const auto mod = passes[i].frameCountMod;
            ShaderProgram::Constants constants{{float(in.width), float(in.height)}, {float(in.width), float(in.height)}, {float(sizes[i].width), float(sizes[i].height)}, float(mod ? frame % mod : frame), 1.f};
            SDL_PushGPUVertexUniformData(cmd, 0, &constants, sizeof(constants));
            SDL_PushGPUVertexUniformData(cmd, 1, previous, sizeof(previous));
            SDL_PushGPUFragmentUniformData(cmd, 0, &constants, sizeof(constants));
            SDL_PushGPUFragmentUniformData(cmd, 1, previous, sizeof(previous));
            auto *sampler = samplers[program.linear];
            SDL_GPUTextureSamplerBinding bindings[] = {
                {i ? targets[i - 1] : input, sampler},
                {lookup ? lookup : original ? input
                                            : targets[i - distance],
                 sampler}};
            SDL_GPUColorTargetInfo target{};
            target.texture = targets[i];
            target.load_op = SDL_GPU_LOADOP_DONT_CARE;
            target.store_op = SDL_GPU_STOREOP_STORE;
            auto *pass = SDL_BeginGPURenderPass(cmd, &target, 1, nullptr);
            SDL_BindGPUGraphicsPipeline(pass, program.pipeline);
            SDL_BindGPUVertexBuffers(pass, 0, &vertex, 1);
            SDL_BindGPUFragmentSamplers(pass, 0, bindings, 2);
            SDL_DrawGPUPrimitives(pass, 4, 1, 0, 0);
            SDL_EndGPURenderPass(pass);
        }
        if (encoded)
            copyRegion(targets.back(), encoded, 0, 0, viewport);
        ++frame;
        return view;
    }
}
#endif
