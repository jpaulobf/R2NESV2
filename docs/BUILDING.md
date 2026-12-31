# Build R2NES V2 from source

[Back to the README](../README.md) · [Technical reference](TECHNICAL.md)

Run the commands below from the repository root. Start with **CMake 3.16+**, **GCC/G++ with C++17 support**, **Git**, and internet access for the first dependency download. CMake fetches SDL **3.4.18**, Dear ImGui **1.93.0**, and zlib **1.3.1**. SDL3 is linked statically with its GPU API enabled.

Both desktop builds put the executable in `bin/`. Keep the `resources/` and `shaders/` directories beside it.

## Windows (MinGW-w64)

Make sure GCC, G++ and `mingw32-make` are on `PATH`.

```powershell
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

## Linux

Install GCC/G++, CMake, Git, and the SDL3 development dependencies listed in the [release workflow](../.github/workflows/release.yml), then run the build script.

```bash
bash build-linux.sh
```

The script builds in `build-linux/`. You can also configure and build manually.

```bash
cmake -S . -B build-linux -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux --parallel
```

## Core-only build

This configuration builds the shared emulation core and its tests without SDL3, Dear ImGui or the desktop application.

```bash
cmake -S . -B build-headless -DCMAKE_BUILD_TYPE=Release -DR2NES_BUILD_GUI=OFF
cmake --build build-headless --parallel
ctest --test-dir build-headless --output-on-failure
```

On Windows, add `-G "MinGW Makefiles"` if using MinGW. The core still uses
zlib for ZIP support. CMake fetches it on the first configuration. Headless
test executables are placed in `build-headless/bin/`. SDL audio, event and
window integration tests are available only with `R2NES_BUILD_GUI=ON` (the
default). The snapshot buffer and core tests run in both configurations.

## Offline ROM tester

Build the `R2NESV2-Tester` target to scan a ROM directory without opening the GUI.
The [offline tester guide](RomTester.md) covers batch options, screenshots,
the interactive HTML report and the filters for missing mappers and unsupported UNIF boards.

## Tests

Tests are enabled by default. Use the command that matches your build directory.

```bash
ctest --test-dir build --output-on-failure
# For the Linux build directory
ctest --test-dir build-linux --output-on-failure
```

The SDL integration test uses dummy audio/video drivers, software rendering, and virtual gamepads, so it can run without a desktop session. More details and individual test commands are in [tests/README.md](../tests/README.md).
