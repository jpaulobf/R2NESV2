#ifdef _WIN32
#include "ShaderProgram.h"
#include <d3dcompiler.h>
#include <wincodec.h>
#include <cstring>
#include <fstream>
#include <regex>

namespace R2NES::Core::ShaderProgram
{
    namespace
    {
        std::string expand(const std::filesystem::path &path, unsigned depth = 0)
        {
            // Expande includes relativos antes da compilação. O limite também
            // evita recursão indefinida se houver dependências cíclicas.
            if (depth > 32)
                throw std::runtime_error("Shader include nesting exceeds limit");
            std::ifstream file(path);
            if (!file)
                throw std::runtime_error("Cannot open shader: " + path.string());
            std::ostringstream output;
            std::string line;
            std::smatch match;
            const std::regex includePattern(R"re(^\s*#\s*include\s*"([^"]+)")re");
            while (std::getline(file, line))
            {
                if (std::regex_search(line, match, includePattern))
                    output << expand(path.parent_path() / match[1].str(), depth + 1);
                else
                    output << line << '\n';
            }
            return output.str();
        }

        void replaceAll(std::string &s, const std::string &from, const std::string &to)
        {
            for (size_t pos = 0; (pos = s.find(from, pos)) != std::string::npos; pos += to.size())
                s.replace(pos, from.size(), to);
        }

    }

    void load(const std::filesystem::path &preset, std::vector<ShaderPass> &passes,
              std::filesystem::path &lookup, Parameters &parameterDefaults)
    {
        std::string error;
        std::map<std::string, std::string> overrides;
        if (!loadShaderPreset(preset, passes, error, &lookup, &overrides))
            throw std::runtime_error(error);
        if (passes.size() != 1 && passes.size() != 2 && passes.size() != 4 && passes.size() != 3 && passes.size() != 6 && passes.size() != 7 && passes.size() != 8)
            throw std::runtime_error("Unsupported number of shader passes");
        // Recolhe os valores padrão declarados pelos passes. Isso não
        // implementa uma interface geral de parâmetros configuráveis.
        const std::regex parameterPattern(R"re(#pragma\s+parameter\s+(\w+)\s+"[^"]*"\s+([-+0-9.eE]+))re");
        for (const auto &pass : passes)
        {
            const std::string text = expand(pass.source);
            for (std::sregex_iterator it(text.begin(), text.end(), parameterPattern), end; it != end; ++it)
                parameterDefaults.emplace((*it)[1].str(), (*it)[2].str());
        }
        for (const auto &parameter : overrides)
        {
            if (!parameterDefaults.count(parameter.first) || passes.size() != 1 ||
                passes[0].source.filename() != "crt-lottes.cg")
                throw std::runtime_error("Unsupported shader parameter: " + parameter.first);
            parameterDefaults[parameter.first] = parameter.second;
        }
    }

    std::vector<uint8_t> readLookup(const std::filesystem::path &path, unsigned &width, unsigned &height)
    {
        // O WIC decodifica a LUT para RGBA sem pré-multiplicar o alfa;
        // a textura resultante é imutável e reutilizada entre quadros.
        struct ComSession
        {
            HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            ~ComSession()
            {
                if (SUCCEEDED(result))
                    CoUninitialize();
            }
        } session;
        if (FAILED(session.result) && session.result != RPC_E_CHANGED_MODE)
            require(session.result, "Initialize COM");
        Com<IWICImagingFactory> factory;
        require(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                 IID_IWICImagingFactory, reinterpret_cast<void **>(factory.put())),
                "Create image decoder");
        Com<IWICBitmapDecoder> decoder;
        require(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad,
                                                   decoder.put()),
                "Open shader LUT");
        Com<IWICBitmapFrameDecode> frame;
        require(decoder->GetFrame(0, frame.put()), "Read shader LUT frame");
        Com<IWICFormatConverter> converter;
        require(factory->CreateFormatConverter(converter.put()), "Create LUT converter");
        require(converter->Initialize(frame.get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
                                      nullptr, 0, WICBitmapPaletteTypeCustom),
                "Convert LUT to RGBA");
        require(converter->GetSize(&width, &height), "Read LUT dimensions");
        if (!width || !height || width > 4096 || height > 4096)
            throw std::runtime_error("Invalid LUT dimensions");
        std::vector<uint8_t> rgba(static_cast<size_t>(width) * height * 4);
        require(converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(rgba.size()), rgba.data()), "Read LUT pixels");
        return rgba;
    }

    Bytecode compile(const ShaderPass &pass, const Parameters &parameterDefaults, bool direct12)
    {
        // Os presets integrados usam interfaces Cg diferentes. As
        // adaptações abaixo ocorrem apenas na cópia carregada em memória;
        // elas não alteram os arquivos originais dos shaders.
        std::string source = expand(pass.source);
        if (pass.source.filename() == "crt-lottes.cg")
        {
            // A implementação usa os defaults dos #pragma e as opções do
            // preset, mesmo sem habilitar uniforms PARAMETER_UNIFORM.
            for (const auto &parameter : parameterDefaults)
            {
                const std::regex definition("(^|\\n)[ \\t]*#define[ \\t]+" + parameter.first + "[ \\t]+[^\\r\\n]*");
                source = std::regex_replace(source, definition, "$1#define " + parameter.first + " " + parameter.second);
            }
        }
        unsigned previousDistance = 0;
        std::smatch previousMatch;
        if (std::regex_search(source, previousMatch, std::regex(R"(PASSPREV([0-9]+))")))
            previousDistance = static_cast<unsigned>(std::stoul(previousMatch[1].str()));
        const bool legacy = source.find("COMPAT_IN_VERTEX") == std::string::npos;
        if (legacy)
        {
            // Adapta as entradas Cg antigas para buffers e texturas HLSL.
            // PASSPREVn e ORIG serão associados às texturas no render().
            source = std::regex_replace(source, std::regex(R"(struct\s+prev\s*\{[^}]*\}\s*;)"), "");
            source = std::regex_replace(source, std::regex(R"(struct\s+orig\s*\{[^}]*\}\s*;)"), "");
            source = std::regex_replace(source, std::regex(R"(struct\s+input\s*\{([^}]*)\}\s*;)"),
                                        "struct input {$1};\ncbuffer LegacyInput : register(b0) { input IN; };\n");
            source = std::regex_replace(source, std::regex(R"(uniform\s+float4x4\s+modelViewProj\s*,)"), "");
            source = std::regex_replace(source, std::regex(R"(,\s*prev\s+PASSPREV[0-9]+)"), "");
            source = std::regex_replace(source, std::regex(R"(prev\s+PASSPREV[0-9]+\s*,)"), "");
            source = std::regex_replace(source, std::regex(R"(orig\s+ORIG\s*,)"), "");
            source = std::regex_replace(source, std::regex(R"(,\s*uniform\s+input\s+IN)"), "");
            source = std::regex_replace(source, std::regex(R"(,\s*uniform\s+sampler2D\s+\w+\s*:\s*TEXUNIT0)"), "");
            source = std::regex_replace(source, std::regex(R"(float4\s+position\s*:\s*POSITION\s*;)"), "float4 position : SV_POSITION;",
                                        std::regex_constants::format_first_only);
            source = std::regex_replace(source, std::regex(R"(\)\s*:\s*COLOR\s*\{)"), ") : SV_Target {");
            source = std::regex_replace(source, std::regex(R"(PASSPREV[0-9]+\.texture_size)"), "previousSize");
            source = std::regex_replace(source, std::regex(R"(PASSPREV[0-9]+\.tex_coord)"), "texCoord");
            source = std::regex_replace(source, std::regex(R"(PASSPREV[0-9]+\.texture)"), "previousTexture");
            source = std::regex_replace(source, std::regex(R"(#ifdef\s+HLSL_4\s+float4\s+position\s*=\s*VIN\.position;\s*float2\s+texCoord\s*=\s*VIN\.texCoord;\s*#else\s+OUT\.Color\s*=\s*color;\s*#endif)"), "");
            replaceAll(source, "ORIG.texture", "previousTexture");
            for (const auto &parameter : parameterDefaults)
                replaceAll(source, "const static float " + parameter.first + " = 0.0;",
                           "const static float " + parameter.first + " = " + parameter.second + ";");
            replaceAll(source, "float4(wa*wb)", "float4(wa*wb, wa*wb, wa*wb, wa*wb)");
            replaceAll(source, "float4(1)", "float4(1, 1, 1, 1)");
            source = "Texture2D s0 : register(t0);\nTexture2D s_p : register(t0);\nTexture2D decal : register(t0);\n"
                     "Texture2D previousTexture : register(t1);\nSamplerState sourceSampler : register(s0);\n"
                     "cbuffer PreviousInfo : register(b1) { float2 previousSize; };\n"
                     "#define tex2D(t, uv) t.Sample(sourceSampler, uv)\n" +
                     source;
        }
        else
        {
            const auto vertexInput = source.find("float4 position : COMPAT_POS;");
            if (vertexInput == std::string::npos)
                throw std::runtime_error("Unsupported shader vertex input");
            source.replace(vertexInput, std::strlen("float4 position : COMPAT_POS;"), "float4 position : POSITION;");
        }
        // O quad já está em coordenadas de recorte, então a matriz é a
        // identidade. A matriz NTSC precisa ser static para que o HLSL
        // use o inicializador em vez de esperar um uniform externo.
        replaceAll(source, "mul(modelViewProj, position)", "position");
        replaceAll(source, "const float3x3 mix_mat", "static const float3x3 mix_mat");
        // Em reduções exatas (HQ2 a 1x), o UV interpolado cai entre dois texels.
        // Calcule o vizinho pelo centro do pixel para os dois drivers concordarem.
        if (pass.source.filename() == "stock.cg" && !pass.linear)
            replaceAll(source, "COMPAT_Sample(decal, VOUT.texCoord)",
                       "decal.Load(int3(((2 * uint2(VOUT.position.xy) + 1) * uint2(texture_size)) / "
                       "(2 * uint2(output_size)), 0))");
        D3D_SHADER_MACRO macros[] = {{"HLSL_4", "1"}, {nullptr, nullptr}};
        if (direct12)
        {
            // O SDL usa TEXCOORDn para os atributos e separa recursos por estágio.
            source = std::regex_replace(source, std::regex(R"(:\s*POSITION\b)"), ": TEXCOORD2");
            source = std::regex_replace(source, std::regex(R"(float4\s+color\s*:\s*COLOR\b)"), "float4 color : TEXCOORD1");
            source = std::regex_replace(source, std::regex(R"(uniform\s+COMPAT_Texture2D\(decal\)\s*(?::\s*TEXUNIT0)?;)"),
                                        "Texture2D decal : register(t0);");
            source = std::regex_replace(source, std::regex(R"(uniform\s+COMPAT_Texture2D\(LUT\)\s*:\s*TEXUNIT1;)"),
                                        "Texture2D LUT : register(t1);");
            source = std::regex_replace(source, std::regex(R"(SamplerState (LinearSampler|PointSampler) \{[^}]*\};)"),
                                        "SamplerState $1 : register(s0);");
            replaceAll(source, "PointSampler : register(s0)", "PointSampler : register(s1)");
            source = std::regex_replace(source, std::regex(R"(register\(([ts][^)]+)\))"), "register($1, space2)");
        }
        Com<ID3DBlob> vs, ps, diagnostics;
        auto runCompiler = [&](const char *entry, const char *profile, Com<ID3DBlob> &blob)
        {
            if (direct12)
                source = std::regex_replace(source, std::regex(R"(register\((b\d+)(, space\d)?\))"),
                                            profile[0] == 'v' ? "register($1, space1)" : "register($1, space3)");
            HRESULT result = D3DCompile(source.data(), source.size(), pass.source.string().c_str(), macros,
                                        nullptr, entry, profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                                        blob.put(), diagnostics.put());
            if (FAILED(result))
                throw std::runtime_error("Shader compilation failed for " + pass.source.string() + ": " +
                                         (diagnostics.get() ? static_cast<const char *>(diagnostics->GetBufferPointer()) : "unknown error"));
        };
        runCompiler("main_vertex", direct12 ? "vs_5_1" : "vs_4_0", vs);
        runCompiler("main_fragment", direct12 ? "ps_5_1" : "ps_4_0", ps);
        auto bytes = [](ID3DBlob *blob)
        {
            auto *data = static_cast<uint8_t *>(blob->GetBufferPointer());
            return std::vector<uint8_t>(data, data + blob->GetBufferSize());
        };
        return {bytes(vs.get()), bytes(ps.get()), previousDistance, legacy, pass.source.filename() == "crt-hyllian-3d.cg"};
    }
}
#endif
