# R2NES V2 technical reference

[Back to the README](../README.md) · [Player guide](PLAYING.md) · [Build guide](BUILDING.md) · [Test documentation](../tests/README.md)

## ROMs and archives

R2NES reads iNES, NES 2.0 and supported UNIF images. It recognizes UNIF by file contents, even with a `.nes` extension. The maximum image size is 64 MiB.

ZIP archives can be up to 128 MiB. The loader supports stored and DEFLATE entries, including data descriptors, and verifies sizes and CRCs. Encrypted, multi-disk and ZIP64 archives are unsupported.

## Region detection

**Options → System → Region → Auto** reads the ROM header, including the image inside a ZIP. Single-region games lock the timing to NTSC or PAL. Vs. System always uses NTSC. Switching cartridges applies the new ROM’s timing. Unloading restores the previous preference.

| Format | Timing field |
| --- | --- |
| iNES | Byte 9 and the optional byte 10 extension. A zeroed TV field defaults to NTSC. |
| NES 2.0 | Byte 12 distinguishes NTSC, PAL, multi-region and Dendy. |
| UNIF | The optional `TVCI` chunk identifies NTSC, PAL or multi-region. |

Auto defaults to NTSC for multi-region games, unknown regions and Dendy images. These allow manual selection of NTSC or PAL. Native Dendy timing is unsupported.

## Cartridge support

A mapper controls how the console accesses cartridge memory. Check the [game compatibility list](../COMPATIBILITY_LIST.md) for individual titles and the [board tests](../tests/README.md) for supported memory sizes and variants.

| Mapper range | Implemented IDs |
| --- | --- |
| 0–49 | 0, 1, 2, 3, 4, 5, 7, 9, 10, 11, 15, 16, 17, 23, 27, 34, 40 |
| 50–99 | 51, 52, 58, 64, 66, 68, 69, 71, 79, 83, 88, 90, 91, 99 |
| 100–199 | 118, 132, 143, 144, 147, 150, 164, 187, 189 |
| 200–255 | 202, 210, 211, 212, 228, 244 |
| Vs. boards only | 67, 75, 206 |

Supported UNIF boards include `BNROM`, `NINA-001`, `NINA-002`, `UNL-22211`, `CNROM`, `SA-016-1M`, `SA-NROM`, `TC-U01-1.5M` and `Sachen-74LS374N`.

### Board variants and exceptions

- Mapper 17 runs Super Magic Card game images. Use save states for progress. Work RAM is volatile even if a legacy iNES header sets the battery flag.
- Mapper 23 supports the iNES VRC4-compatible superset and NES 2.0 submappers 1 (VRC4f), 2 (VRC4e) and 3 (VRC2b). Mapper 27 uses the VRC4 core with direct A0/A1 decoding.
- Mapper 34 selects NINA-001/002 for NES 2.0 submapper 1 and BNROM for submapper 2. With no submapper, CHR-ROM above 8 KiB selects NINA.
- Mapper 52 supports the MMC3 multicart variant. Mixed CHR-ROM/CHR-RAM submappers are unsupported.
- Mapper 83 supports single-game submappers 0 and 1. Mapper 91 supports submapper 0.
- Mapper 132 supports the TXC 05-00002-010 ASIC with fixed horizontal or vertical mirroring. The alternate 74LS161 board is unsupported.
- Mapper 144 (AGCI-50282) uses the ROM value for D0 during bus conflicts. Legacy Death Race images with CRC32 `5CAA3E61` and the original mapper 11 header are identified as mapper 144 in memory.
- Mapper 147 supports the 72-pin latch variant. The JV001 variant is unsupported. Mapper 150 supports the CPU D2 pad setting.
- Mapper 210 supports Namco 175 and 340 boards.
- R2NES corrects the mapper or CHR bank order for known legacy dumps of *Mortal Kombat 2* (CRC `60BFEB0C`) and *Mario 7-in-1* (CRC `68FE207F`). These corrections preserve the ROM file and save identifier.

### Vs. UniSystem

Vs. games use cabinet inputs, RGB palettes and four-screen VRAM. Two single-side DualSystem dumps use [simulated replies](../tests/README.md#mapper-99-vs-system). Full DualSystem operation is unsupported.

Vs. Super Mario Bros. sets `98E3C75A` and `7CFF0F84` have named DIP options for coinage, lives, bonus life, timer and continues. The usual PPU is **2C04-0004**. See the [cabinet controls](PLAYING.md#play-a-vs-unisystem-game) for coin input and free play.

## Saves and settings

Paths are relative to the working directory. See [Save and resume](PLAYING.md#save-and-resume) for slot selection and automatic loading.

| Location | Contents |
| --- | --- |
| `savestates/` | Three slots per game. NTSC uses `R2Na` and PAL uses `R2Nb`. |
| `battery/<ROM CRC32>.sav` | Persistent cartridge memory for supported boards. |
| `resources/config.ini` | Preferences, including per-game auto-load settings keyed by ROM CRC32. |

Save states cannot cross regions. The current build rejects older formats, and earlier versions cannot read the current formats.

Battery-backed RAM is supported on applicable boards for mappers 1, 4, 5, 10, 15, 23, 27, 52, 68, 69, 118 and 210. Mappers 16 and 164 support serial EEPROM. Mapper 9 supports explicitly declared RAM extensions. Standard Punch-Out!! has no battery.

## Emulation and debugging

R2NES uses C++17, SDL3 and Dear ImGui. A dedicated thread runs the emulator while the main thread presents a snapshot of the previous frame.

- **CPU** — Cycle-based bus accesses stay synchronized with the PPU. Tests cover interrupts, unofficial instructions, OAM and DMC DMA, open bus and state restoration.
- **PPU** — Backgrounds, sprites, scrolling, Sprite 0 Hit, register behavior, OAM and sprite evaluation. Disable Unlimited Sprites when checking hardware limits.
- **Audio** — Pulse, triangle, noise and DMC channels with individual controls, plus Sunsoft 5B expansion audio.
- **Tools** — CPU disassembler and viewers for RAM, VRAM, OAM, palettes and pattern tables. Game Genie and RAM cheats have master and individual toggles.

### Video and performance

SDL3’s `SDL_Renderer` presents the image. **Options → Display → Render** offers Software, DirectX 11, OpenGL and Vulkan where available. Windows defaults to DirectX 11. Linux uses SDL’s default.

On Windows, **Render with GPU** starts off. Enabling it uses a DirectX 12 compute shader to combine backgrounds and sprites, select palette colors and apply scanlines. PPU timing, mapper accesses, Sprite 0 Hit and Zapper detection stay on the CPU.

Gauss Scanlines, HQ2, ScaleFX, CRT and CRT 3D use Direct3D 11 by default on Windows. With GPU rendering enabled, they run directly on the Direct3D 12 output texture without a frame readback to the CPU. See the [shader notes](SHADERS.md).

Optimizations reduce rewind allocations, repeated CPU instruction classification and PPU bookkeeping. Performance varies by game and settings. See the [frame benchmark](FRAME_BENCHMARK.md).

## Accuracy

The [documented NTSC AccuracyCoin run](ACCURACYCOIN_RESULTS.md) passed **147 of 147 tests** on November 15, 2026. Individual games and board revisions can still have issues. PAL timing and board coverage need further validation. See the [test suite](../tests/README.md) for known limitations.
