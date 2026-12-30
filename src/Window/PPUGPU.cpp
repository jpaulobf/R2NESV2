#include "PPUGPU.h"
#include "Common/VideoDot.h"
#include <algorithm>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#include <d3dcompiler.h>
#endif

namespace R2NES::Core
{
    constexpr unsigned width = 256, height = 240;
    constexpr Uint32 inputBytes = width * height * sizeof(uint32_t);

    PPUGPU::~PPUGPU()
    {
        if (view_)
            SDL_DestroyTexture(view_);
        if (output_)
            SDL_ReleaseGPUTexture(device_, output_);
        if (upload_)
            SDL_ReleaseGPUTransferBuffer(device_, upload_);
        if (input_)
            SDL_ReleaseGPUBuffer(device_, input_);
        if (pipeline_)
            SDL_ReleaseGPUComputePipeline(device_, pipeline_);
    }

    bool PPUGPU::initialize(SDL_Renderer *renderer)
    {
#ifdef _WIN32
        device_ = SDL_GetGPURendererDevice(renderer);
        if (!device_ || SDL_strcmp(SDL_GetGPUDeviceDriver(device_), "direct3d12") != 0)
            return SDL_SetError("PPUGPU requires Direct3D 12");
        static constexpr char shader[] =
#include "NESShader.inc"
            ;
        ID3DBlob *code = nullptr, *errors = nullptr;
        const auto hr = D3DCompile(shader, sizeof(shader) - 1, "nes.hlsl", nullptr, nullptr, "main", "cs_5_1",
                                   D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
        if (errors)
        {
            SDL_Log("PPUGPU: %s", static_cast<char *>(errors->GetBufferPointer()));
            errors->Release();
        }
        if (FAILED(hr))
            return SDL_SetError("Unable to compile NES compute shader");
        SDL_GPUComputePipelineCreateInfo info{};
        info.code = static_cast<const Uint8 *>(code->GetBufferPointer());
        info.code_size = code->GetBufferSize();
        info.entrypoint = "main";
        info.format = SDL_GPU_SHADERFORMAT_DXBC;
        info.num_readonly_storage_buffers = info.num_readwrite_storage_textures = info.num_uniform_buffers = 1;
        info.threadcount_x = info.threadcount_y = 16;
        info.threadcount_z = 1;
        pipeline_ = SDL_CreateGPUComputePipeline(device_, &info);
        code->Release();
        if (!pipeline_)
            return false;
        const SDL_GPUBufferCreateInfo in{SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ, inputBytes, 0};
        const SDL_GPUTransferBufferCreateInfo up{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, in.size, 0};
        input_ = SDL_CreateGPUBuffer(device_, &in);
        upload_ = SDL_CreateGPUTransferBuffer(device_, &up);
        SDL_GPUTextureCreateInfo out{};
        out.type = SDL_GPU_TEXTURETYPE_2D;
        out.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        out.usage = SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        out.width = width;
        out.height = height;
        out.layer_count_or_depth = out.num_levels = 1;
        output_ = SDL_CreateGPUTexture(device_, &out);
        if (!output_ || !input_ || !upload_)
            return false;
        renderer_ = renderer;
        view_ = createGPUView(renderer, output_, width, height);
        static_assert(VideoDot::PaletteCount == 5 && sizeof(Parameters) == 81 * 16);
        for (unsigned i = 0; i < VideoDot::PaletteCount; ++i)
            std::copy_n(VideoDot::palettes[i], 64, params_.palettes.begin() + i * 64);
        return view_ != nullptr;
#else
        (void)renderer;
        return SDL_SetError("PPUGPU requires Windows and Direct3D 12");
#endif
    }

    SDL_Texture *createGPUView(SDL_Renderer *renderer, SDL_GPUTexture *texture, int width, int height)
    {
        SDL_Texture *view = nullptr;
        const auto props = SDL_CreateProperties();
        if (!props)
            return nullptr;
        if (SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, SDL_PIXELFORMAT_RGBA32) &&
            SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, width) &&
            SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, height) &&
            SDL_SetPointerProperty(props, SDL_PROP_TEXTURE_CREATE_GPU_TEXTURE_POINTER, texture))
            view = SDL_CreateTextureWithProperties(renderer, props);
        SDL_DestroyProperties(props);
        if (view && !SDL_SetTextureBlendMode(view, SDL_BLENDMODE_NONE))
        {
            SDL_DestroyTexture(view);
            return nullptr;
        }
        return view;
    }

    bool PPUGPU::setShader(const std::filesystem::path &preset, std::string &error)
    {
#ifdef _WIN32
        try
        {
            std::unique_ptr<GPUShaderPipeline> next;
            if (!preset.empty())
            {
                next = std::make_unique<GPUShaderPipeline>(renderer_);
                next->initialize(preset);
            }
            effect_ = std::move(next);
            error.clear();
            return true;
        }
        catch (const std::exception &e)
        {
            error = e.what();
            return false;
        }
#else
        error = "PPUGPU requires Windows";
        return false;
#endif
    }

    SDL_Texture *PPUGPU::present(const uint32_t *dots, float scanlineFactor, SDL_Rect srcRect, ShaderPassSize viewport)
    {
        auto *mapped = SDL_MapGPUTransferBuffer(device_, upload_, true);
        if (!mapped)
            return nullptr;
        std::memcpy(mapped, dots, inputBytes);
        SDL_UnmapGPUTransferBuffer(device_, upload_);
        auto *cmd = SDL_AcquireGPUCommandBuffer(device_);
        if (!cmd)
            return nullptr;
        const SDL_GPUTransferBufferLocation src{upload_, 0};
        const SDL_GPUBufferRegion dst{input_, 0, inputBytes};
        auto *copy = SDL_BeginGPUCopyPass(cmd);
        SDL_UploadToGPUBuffer(copy, &src, &dst, true);
        SDL_EndGPUCopyPass(copy);

        SDL_GPUStorageTextureReadWriteBinding binding{};
        binding.texture = output_;
        auto *pass = SDL_BeginGPUComputePass(cmd, &binding, 1, nullptr, 0);
        SDL_BindGPUComputePipeline(pass, pipeline_);
        SDL_BindGPUComputeStorageBuffers(pass, 0, &input_, 1);
        params_.scanlineFactor = scanlineFactor;
        SDL_PushGPUComputeUniformData(cmd, 0, &params_, sizeof(params_));
        SDL_DispatchGPUCompute(pass, width / 16, height / 16, 1);
        SDL_EndGPUComputePass(pass);
        auto *image = view_;
#ifdef _WIN32
        if (effect_ && viewport.width > 0 && viewport.height > 0)
        {
            try
            {
                image = effect_->render(cmd, output_, srcRect, viewport);
            }
            catch (const std::exception &e)
            {
                SDL_CancelGPUCommandBuffer(cmd);
                SDL_SetError("%s", e.what());
                return nullptr;
            }
        }
#endif
        return SDL_SubmitGPUCommandBuffer(cmd) ? image : nullptr;
    }
}