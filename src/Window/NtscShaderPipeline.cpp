#include "NtscShaderPipeline.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11.h>
#include "ShaderProgram.h"
#include <cstring>
#include <map>
#include <sstream>
#include <stdexcept>

namespace R2NES::Core
{
    namespace
    {
        using namespace ShaderProgram;
        // Cada saída intermediária pode ser escrita como alvo e lida como textura.
        struct Target
        {
            Com<ID3D11Texture2D> texture;
            Com<ID3D11RenderTargetView> target;
            Com<ID3D11ShaderResourceView> resource;
        };
        struct Program
        {
            Com<ID3D11VertexShader> vertex;
            Com<ID3D11PixelShader> pixel;
            Com<ID3D11InputLayout> layout;
            unsigned previousDistance = 0; // Distância indicada por PASSPREVn.
            bool explicitPointSampling = false;
        };
    }

    struct NtscShaderPipeline::Impl
    {
        // O dispositivo é independente do renderer SDL da janela principal.
        Com<ID3D11Device> device;
        Com<ID3D11DeviceContext> context;
        Com<ID3D11Buffer> vertices, constants, previousConstants;
        Com<ID3D11SamplerState> nearest, linear;
        std::vector<ShaderPass> passes;
        std::map<std::string, std::string> parameterDefaults;
        std::vector<std::unique_ptr<Program>> programs;
        std::unique_ptr<Target> input;
        std::vector<std::unique_ptr<Target>> targets;
        Com<ID3D11Texture2D> staging;
        Com<ID3D11Texture2D> lookupTexture;
        Com<ID3D11ShaderResourceView> lookupResource;
        ShaderPassSize cachedSource{0, 0}, cachedViewport{0, 0};
        uint64_t frame = 0;

        void loadLookup(const std::filesystem::path &path)
        {
            unsigned width, height;
            auto rgba = ShaderProgram::readLookup(path, width, height);
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = width;
            desc.Height = height;
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_IMMUTABLE;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA data{};
            data.pSysMem = rgba.data();
            data.SysMemPitch = width * 4;
            require(device->CreateTexture2D(&desc, &data, lookupTexture.put()), "Create LUT texture");
            require(device->CreateShaderResourceView(lookupTexture.get(), nullptr, lookupResource.put()), "Create LUT resource");
        }

        void compile(const ShaderPass &pass)
        {
            const auto code = ShaderProgram::compile(pass, parameterDefaults, false);
            const bool legacy = code.legacy;
            auto program = std::make_unique<Program>();
            program->previousDistance = code.previousDistance;
            program->explicitPointSampling = code.explicitPointSampling;
            require(device->CreateVertexShader(code.vertex.data(), code.vertex.size(), nullptr, program->vertex.put()), "CreateVertexShader");
            require(device->CreatePixelShader(code.pixel.data(), code.pixel.size(), nullptr, program->pixel.put()), "CreatePixelShader");
            D3D11_INPUT_ELEMENT_DESC elements[] = {
                {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
                {legacy ? "COLOR" : "TEXCOORD", legacy ? 0u : 1u,
                 legacy ? DXGI_FORMAT_R32G32B32A32_FLOAT : DXGI_FORMAT_R32G32_FLOAT, 0, legacy ? 32u : 24u, D3D11_INPUT_PER_VERTEX_DATA, 0}};
            require(device->CreateInputLayout(elements, 3, code.vertex.data(), code.vertex.size(), program->layout.put()), "CreateInputLayout");
            programs.push_back(std::move(program));
        }

        void initialize(const std::filesystem::path &preset)
        {
            std::filesystem::path lookup;
            ShaderProgram::load(preset, passes, lookup, parameterDefaults);
            D3D_FEATURE_LEVEL level;
            HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
                                           D3D11_SDK_VERSION, device.put(), &level, context.put());
            // Se não houver dispositivo de hardware, tenta o WARP por software.
            if (FAILED(hr))
                hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
                                       D3D11_SDK_VERSION, device.put(), &level, context.put());
            require(hr, "D3D11CreateDevice");
            if (!lookup.empty())
                loadLookup(lookup);
            for (const auto &pass : passes)
                compile(pass);
            D3D11_BUFFER_DESC desc{};
            desc.ByteWidth = sizeof(quad);
            desc.Usage = D3D11_USAGE_IMMUTABLE;
            desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            D3D11_SUBRESOURCE_DATA data{};
            data.pSysMem = quad;
            require(device->CreateBuffer(&desc, &data, vertices.put()), "Create vertex buffer");
            desc = {};
            desc.ByteWidth = sizeof(Constants);
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            require(device->CreateBuffer(&desc, nullptr, constants.put()), "Create constant buffer");
            desc.ByteWidth = 16;
            require(device->CreateBuffer(&desc, nullptr, previousConstants.put()), "Create previous pass constant buffer");
            D3D11_SAMPLER_DESC sampler{};
            sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
            sampler.MaxLOD = D3D11_FLOAT32_MAX;
            sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
            require(device->CreateSamplerState(&sampler, nearest.put()), "Create nearest sampler");
            sampler.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
            require(device->CreateSamplerState(&sampler, linear.put()), "Create linear sampler");
        }

        std::unique_ptr<Target> createTarget(ShaderPassSize size, bool floating, bool srgb = false)
        {
            auto result = std::make_unique<Target>();
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = size.width;
            desc.Height = size.height;
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = floating ? DXGI_FORMAT_R32G32B32A32_FLOAT : srgb ? DXGI_FORMAT_B8G8R8A8_UNORM_SRGB
                                                                           : DXGI_FORMAT_B8G8R8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            require(device->CreateTexture2D(&desc, nullptr, result->texture.put()), "Create pass texture");
            require(device->CreateRenderTargetView(result->texture.get(), nullptr, result->target.put()), "Create render target");
            require(device->CreateShaderResourceView(result->texture.get(), nullptr, result->resource.put()), "Create shader resource");
            return result;
        }

        void render(const uint32_t *pixels, int pitch, ShaderPassSize source, ShaderPassSize viewport, std::vector<uint32_t> &output)
        {
            std::string error;
            std::vector<ShaderPassSize> sizes;
            if (!pixels || pitch < source.width || !planShaderPasses(passes, source, viewport, sizes, error))
                throw std::runtime_error(error.empty() ? "Invalid input frame" : error);
            if (sizes.back().width != viewport.width || sizes.back().height != viewport.height || passes.back().floatingPoint)
                throw std::runtime_error("NTSC final pass must produce an 8-bit viewport-sized image");
            if (!input || source.width != cachedSource.width || source.height != cachedSource.height ||
                viewport.width != cachedViewport.width || viewport.height != cachedViewport.height)
            {
                // Recria as texturas apenas quando a origem ou a saída muda.
                // Prepara todos os novos recursos antes de substituir os atuais.
                auto newInput = createTarget(source, false);
                std::vector<std::unique_ptr<Target>> newTargets;
                for (size_t i = 0; i < passes.size(); ++i)
                    newTargets.push_back(createTarget(sizes[i], passes[i].floatingPoint, passes[i].srgb));
                D3D11_TEXTURE2D_DESC desc{};
                newTargets.back()->texture->GetDesc(&desc);
                desc.Usage = D3D11_USAGE_STAGING;
                desc.BindFlags = 0;
                desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                Com<ID3D11Texture2D> newStaging;
                require(device->CreateTexture2D(&desc, nullptr, newStaging.put()), "Create readback texture");
                // Mantém uma referência própria após a destruição de newStaging.
                ID3D11Texture2D *stagingTexture = newStaging.get();
                stagingTexture->AddRef();
                staging.reset();
                *staging.put() = stagingTexture;
                input = std::move(newInput);
                targets = std::move(newTargets);
                cachedSource = source;
                cachedViewport = viewport;
            }
            output.resize(static_cast<size_t>(viewport.width) * viewport.height);
            context->UpdateSubresource(input->texture.get(), 0, nullptr, pixels, pitch * sizeof(uint32_t), 0);
            UINT stride = sizeof(Vertex), offset = 0;
            ID3D11Buffer *vertex = vertices.get(), *constant = constants.get();
            context->IASetVertexBuffers(0, 1, &vertex, &stride, &offset);
            context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
            context->VSSetConstantBuffers(0, 1, &constant);
            context->PSSetConstantBuffers(0, 1, &constant);
            ID3D11Buffer *previousConstant = previousConstants.get();
            context->VSSetConstantBuffers(1, 1, &previousConstant);
            context->PSSetConstantBuffers(1, 1, &previousConstant);
            ShaderPassSize previous = source;
            for (size_t i = 0; i < passes.size(); ++i)
            {
                // Atualiza as dimensões e o contador esperados por este passe.
                Constants c = {{float(previous.width), float(previous.height)}, {float(previous.width), float(previous.height)}, {float(sizes[i].width), float(sizes[i].height)}, float(passes[i].frameCountMod ? frame % passes[i].frameCountMod : frame), 1.0f};
                context->UpdateSubresource(constants.get(), 0, nullptr, &c, 0, 0);
                D3D11_VIEWPORT vp{0, 0, float(sizes[i].width), float(sizes[i].height), 0, 1};
                context->RSSetViewports(1, &vp);
                ID3D11RenderTargetView *rt = targets[i]->target.get();
                context->OMSetRenderTargets(1, &rt, nullptr);
                context->IASetInputLayout(programs[i]->layout.get());
                context->VSSetShader(programs[i]->vertex.get(), nullptr, 0);
                context->PSSetShader(programs[i]->pixel.get(), nullptr, 0);
                const unsigned distance = programs[i]->previousDistance;
                if (distance > i + 1)
                    throw std::runtime_error("Previous shader pass is unavailable");
                // PASSPREVn pode apontar para uma saída anterior ou para o
                // framebuffer original. Quando não há PASSPREV, a imagem
                // original também atende aos shaders que usam ORIG.
                const bool useOriginal = !distance || distance == i + 1;
                const auto previousSize = useOriginal ? source : sizes[i - distance];
                const float previousData[] = {float(previousSize.width), float(previousSize.height), 0, 0};
                context->UpdateSubresource(previousConstants.get(), 0, nullptr, previousData, 0, 0);
                ID3D11ShaderResourceView *previousResource = useOriginal ? input->resource.get() : targets[i - distance]->resource.get();
                // O slot 0 recebe a entrada do passe; o slot 1 recebe a LUT,
                // quando existente, ou a textura anterior/original solicitada.
                ID3D11ShaderResourceView *resources[] = {i ? targets[i - 1]->resource.get() : input->resource.get(),
                                                         lookupResource.get() ? lookupResource.get() : previousResource};
                context->PSSetShaderResources(0, 2, resources);
                const bool useLinear = passes[i].linear && !programs[i]->explicitPointSampling;
                ID3D11SamplerState *samplers[] = {useLinear ? linear.get() : nearest.get(), useLinear ? linear.get() : nearest.get()};
                context->PSSetSamplers(0, 2, samplers);
                context->Draw(4, 0);
                ID3D11ShaderResourceView *none[] = {nullptr, nullptr};
                context->PSSetShaderResources(0, 2, none);
                context->OMSetRenderTargets(0, nullptr, nullptr);
                previous = sizes[i];
            }
            // A textura de staging permite copiar o resultado para a CPU;
            // Window o envia novamente ao renderer SDL para apresentação.
            context->CopyResource(staging.get(), targets.back()->texture.get());
            D3D11_MAPPED_SUBRESOURCE mapped{};
            require(context->Map(staging.get(), 0, D3D11_MAP_READ, 0, &mapped), "Read shader output");
            for (int y = 0; y < viewport.height; ++y)
                std::memcpy(output.data() + static_cast<size_t>(y) * viewport.width,
                            static_cast<const char *>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch,
                            static_cast<size_t>(viewport.width) * sizeof(uint32_t));
            context->Unmap(staging.get(), 0);
            ++frame;
        }
    };

    NtscShaderPipeline::NtscShaderPipeline() = default;
    NtscShaderPipeline::~NtscShaderPipeline() = default;
    bool NtscShaderPipeline::initialize(const std::filesystem::path &preset, std::string &error)
    {
        try
        {
            // Preserva uma pipeline já inicializada se a nova preparação falhar.
            auto candidate = std::make_unique<Impl>();
            candidate->initialize(preset);
            impl = std::move(candidate);
            error.clear();
            return true;
        }
        catch (const std::exception &e)
        {
            error = e.what();
            return false;
        }
    }
    bool NtscShaderPipeline::render(const uint32_t *pixels, int pitch, ShaderPassSize source, ShaderPassSize viewport,
                                    std::vector<uint32_t> &output, std::string &error)
    {
        try
        {
            if (!impl)
                throw std::runtime_error("Shader pipeline is not initialized");
            impl->render(pixels, pitch, source, viewport, output);
            error.clear();
            return true;
        }
        catch (const std::exception &e)
        {
            error = e.what();
            return false;
        }
    }
}
#else
namespace R2NES::Core
{
    // Mantém a interface disponível nas outras plataformas, sem alegar que
    // existe um backend de shaders implementado para elas.
    struct NtscShaderPipeline::Impl
    {
    };
    NtscShaderPipeline::NtscShaderPipeline() = default;
    NtscShaderPipeline::~NtscShaderPipeline() = default;
    bool NtscShaderPipeline::initialize(const std::filesystem::path &, std::string &error)
    {
        error = "NTSC shader backend is only available on Windows";
        return false;
    }
    bool NtscShaderPipeline::render(const uint32_t *, int, ShaderPassSize, ShaderPassSize, std::vector<uint32_t> &, std::string &error)
    {
        error = "NTSC shader backend is only available on Windows";
        return false;
    }
}
#endif
