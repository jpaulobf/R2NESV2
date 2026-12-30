#define NOMINMAX
#include "Core/NES.h"
#include "System/RomReader.h"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <iostream>
#include <numeric>
#include <thread>
#ifdef BENCHMARK_GPU
#include "Window/PPUGPU.h"
#endif

namespace
{
    using namespace R2NES;
    using Clock = std::chrono::steady_clock;
    constexpr int warmup = 600, frames = 1200;

    double elapsed(Clock::time_point start)
    {
        return std::chrono::duration<double, std::micro>(Clock::now() - start).count();
    }

    // Only suspend the benchmark thread in a separate profiling run.
    void sample(HANDLE target, const std::atomic<bool> &done, std::vector<uintptr_t> &addresses)
    {
        unsigned seed = 42;
        while (!done)
        {
            seed = seed * 1664525u + 1013904223u;
            auto next = Clock::now() + std::chrono::microseconds(150 + seed % 200);
            while (Clock::now() < next)
                YieldProcessor();
            CONTEXT context{};
            context.ContextFlags = CONTEXT_CONTROL;
            if (SuspendThread(target) == DWORD(-1))
                break;
            const bool ok = GetThreadContext(target, &context);
            ResumeThread(target);
            if (ok)
                addresses.push_back(context.Rip);
        }
    }

#ifdef BENCHMARK_GPU
    template <class Advance>
    void measureGpu(Core::PPU &ppu, Advance advance)
    {
        if (!SDL_Init(SDL_INIT_VIDEO))
            throw std::runtime_error(SDL_GetError());
        std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
            SDL_CreateWindow("Benchmark", 256, 240, SDL_WINDOW_HIDDEN), SDL_DestroyWindow);
        if (!window)
            throw std::runtime_error(SDL_GetError());
        auto props = SDL_CreateProperties();
        SDL_SetPointerProperty(props, SDL_PROP_RENDERER_CREATE_WINDOW_POINTER, window.get());
        SDL_SetStringProperty(props, SDL_PROP_RENDERER_CREATE_NAME_STRING, SDL_GPU_RENDERER);
        SDL_SetStringProperty(props, SDL_PROP_GPU_DEVICE_CREATE_NAME_STRING, "direct3d12");
        std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer(
            SDL_CreateRendererWithProperties(props), SDL_DestroyRenderer);
        SDL_DestroyProperties(props);
        Core::PPUGPU gpu;
        if (!renderer || !gpu.initialize(renderer.get()))
            throw std::runtime_error(SDL_GetError());
        auto *device = SDL_GetGPURendererDevice(renderer.get());
        std::vector<uint32_t> copy(256 * 240);
        double core = 0, transfer = 0, compute = 0, present = 0;
        for (int i = 0; i < warmup + frames; ++i)
        {
            if (i == warmup && !SDL_WaitForGPUIdle(device))
                throw std::runtime_error(SDL_GetError());
            auto start = Clock::now();
            advance();
            double a = elapsed(start);
            std::copy_n(ppu.videoOutput(true), copy.size(), copy.data());
            double b = elapsed(start);
            auto *image = gpu.present(copy.data(), 1.f);
            if (!image)
                throw std::runtime_error(SDL_GetError());
            double c = elapsed(start);
            if (!SDL_RenderClear(renderer.get()) ||
                !SDL_RenderTexture(renderer.get(), image, nullptr, nullptr) ||
                !SDL_RenderPresent(renderer.get()))
                throw std::runtime_error(SDL_GetError());
            if (i >= warmup)
            {
                core += a;
                transfer += b - a;
                compute += c - b;
                present += elapsed(start) - c;
            }
        }
        auto end = Clock::now();
        if (!SDL_WaitForGPUIdle(device))
            throw std::runtime_error(SDL_GetError());
        double drain = elapsed(end);
        std::cout << "serial us/frame core=" << core / frames << " copy=" << transfer / frames
                  << " PPUGPU=" << compute / frames << " SDL=" << present / frames
                  << " drain=" << drain / frames
                  << " total=" << (core + transfer + compute + present + drain) / frames << '\n';
    }
#endif
}

int main(int argc, char **argv)
try
{
    if (argc < 3 || argc > 4)
        throw std::runtime_error("frame-benchmark ROM cpu|layers|uncapped|gpu [samples.txt]");
    const std::string mode = argv[2];
    if (mode != "cpu" && mode != "layers" && mode != "uncapped"
#ifdef BENCHMARK_GPU
        && mode != "gpu"
#endif
    )
        throw std::runtime_error("Unsupported mode for this build");
    std::vector<uint8_t> data;
    auto nes = std::make_unique<Core::NES>();
    if (!System::readRomImage(argv[1], data) ||
        !nes->insertCartridge(std::make_shared<Core::Cartridge>(data)))
        return 2;
    nes->reset();
    auto &ppu = nes->getPpu();
    auto &apu = nes->getApu();
    apu.setAudioOutputSuppressed(mode == "uncapped");
    const bool layers = mode != "cpu";
    ppu.videoOutput(layers);
    auto step = nes->isPAL() ? &Core::NES::stepPAL : &Core::NES::stepNTSC;
    auto advance = [&]
    {
        while (!nes->isFrameComplete())
            (nes.get()->*step)(true);
        nes->clearFrameComplete();
        while (apu.hasSamples())
            apu.getOutputSample();
        ppu.videoOutput(layers);
    };
#ifdef BENCHMARK_GPU
    if (mode == "gpu")
    {
        if (argc != 3)
            throw std::runtime_error("Sample layers separately");
        measureGpu(ppu, advance);
        SDL_Quit();
        return 0;
    }
#endif
    for (int i = 0; i < warmup; ++i)
        advance();

    std::vector<double> times(frames);
    std::atomic<bool> done{false};
    std::vector<uintptr_t> addresses;
    std::thread sampler;
    HANDLE target = nullptr;
    if (argc == 4)
    {
        target = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, GetCurrentThreadId());
        if (!target)
            return 3;
        sampler = std::thread(sample, target, std::cref(done), std::ref(addresses));
    }
    for (auto &time : times)
    {
        auto start = Clock::now();
        advance();
        time = elapsed(start);
    }
    if (sampler.joinable())
    {
        done = true;
        sampler.join();
        CloseHandle(target);
        auto base = reinterpret_cast<uintptr_t>(GetModuleHandle(nullptr));
        std::ofstream out(argv[3]);
        for (auto pc : addresses)
            out << std::hex << pc - base << '\n';
        if (!out.flush() || addresses.empty())
            return 4;
        std::cout << "sampled run (timings include overhead) samples=" << addresses.size() << '\n';
    }
    std::sort(times.begin(), times.end());
    std::cout << mode << " mapper=" << nes->getBus().cart->getMapperId()
              << (nes->isPAL() ? " PAL" : " NTSC") << " frames=" << frames
              << " us/frame mean=" << std::accumulate(times.begin(), times.end(), 0.) / frames
              << " median=" << times[frames / 2] << " p95=" << times[frames * 95 / 100] << '\n';
    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}