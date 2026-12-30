#pragma once
#include "ShaderPreset.h"
#include <cstdint>
#include <sstream>
#include <stdexcept>
#include <windows.h>

namespace R2NES::Core::ShaderProgram
{
    using Parameters = std::map<std::string, std::string>;
    struct Bytecode
    {
        std::vector<uint8_t> vertex, pixel;
        unsigned previousDistance;
        bool legacy, explicitPointSampling;
    };

    // Gerencia uma referência COM e libera o recurso ao sair do escopo.
    // put() descarta a referência anterior antes de receber outra da API.
    template <class T>
    class Com
    {
    public:
        ~Com() { reset(); }
        Com() = default;
        Com(const Com &) = delete;
        Com &operator=(const Com &) = delete;
        T *get() const { return ptr; }
        T **put()
        {
            reset();
            return &ptr;
        }
        T *operator->() const { return ptr; }
        void reset()
        {
            if (ptr)
                ptr->Release();
            ptr = nullptr;
        }

    private:
        T *ptr = nullptr;
    };

    inline void require(HRESULT result, const char *operation)
    {
        if (FAILED(result))
        {
            std::ostringstream s;
            s << operation << " (HRESULT 0x" << std::hex << static_cast<unsigned long>(result) << ')';
            throw std::runtime_error(s.str());
        }
    }

    struct Vertex
    {
        float position[4], uv[2], unused[2], color[4];
    };
    struct Constants
    {
        // A disposição e o preenchimento acompanham os buffers HLSL.
        float video[2], texture[2], output[2], frame, direction, rotation, padding[3];
    };

    inline constexpr Vertex quad[] = {{{-1, 1, 0, 1}, {0, 0}, {}, {1, 1, 1, 1}}, {{1, 1, 0, 1}, {1, 0}, {}, {1, 1, 1, 1}}, {{-1, -1, 0, 1}, {0, 1}, {}, {1, 1, 1, 1}}, {{1, -1, 0, 1}, {1, 1}, {}, {1, 1, 1, 1}}};

    void load(const std::filesystem::path &preset, std::vector<ShaderPass> &passes,
              std::filesystem::path &lookup, Parameters &parameterDefaults);
    std::vector<uint8_t> readLookup(const std::filesystem::path &path, unsigned &width, unsigned &height);
    Bytecode compile(const ShaderPass &pass, const Parameters &parameterDefaults, bool direct12);
}