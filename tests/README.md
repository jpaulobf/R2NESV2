# Test suite overview

Configure and build with CMake, then run all registered checks:

```sh
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The standard suite uses generated fixtures; seven MMC3 diagnostic ROMs are
registered additionally when present in `nestest/blarg` at configuration time.
Their absence means fewer tests, not a pass for those diagnostics. Optional game
ROM smoke tests described below are not included in the default CTest run.
For a build without SDL3 or Dear ImGui, configure with `-DR2NES_BUILD_GUI=OFF`;
the three SDL-dependent tests are omitted, while the core and snapshot tests
remain available. See the root README for the complete commands.

Baseline on 2026-11-03: Windows x64, MinGW GCC 15.2.0, CMake 4.3.1,
Release configuration; incremental build succeeded and all 28 registered
checks passed, including the seven locally available MMC3 ROM diagnostics.
This is a point-in-time result, not a claim that other diagnostics passed.

| Area | Automated coverage | Important limits |
| --- | --- | --- |
| CPU | Cycle-by-cycle regression over 256 opcodes, targeted LAS checks and selected interrupt and state-restore scenarios | The digest is based on the emulator's previous behavior, not an independent hardware oracle; it was updated after LAS and interrupt changes. |
| PPU | Open-bus decay and sprite overflow regressions; mapper tests exercise selected rendering interactions | These do not cover all timing, rendering, or the diagonal sprite-overflow bug. |
| APU | Output suppression, DMC requests and stalls, IRQs, and state preservation under suppression | Comparison against normal output checks regression, not complete audio or timing accuracy. |
| Cartridges | Synthetic mapper, UNIF, battery, cheat and state tests; optional MMC3 diagnostic ROMs | Coverage varies by board and variant; a passing mapper test does not establish full game compatibility. |
| Application | Snapshot buffer, audio manager, event waits and SDL integration with dummy drivers | Physical devices, audible output and real graphics drivers are not covered. |

Historical CPU/APU diagnostic failures are recorded in the mapper 4 section
below; they are not registered in the default suite and have not been rechecked
by simply running CTest. See the individual sections for precise scenarios.

## Mapper 132 (TXC 22211)

`mapper132-tests` uses synthetic iNES, NES 2.0 and UNIF images to check the
[TXC ASIC](https://www.nesdev.org/wiki/INES_Mapper_132). It covers 16/32/64 KiB
PRG-ROM, 8/16/32 KiB CHR-ROM, register mirrors, open bus, inversion, increment
wraparound and the separate bank latch. It also checks reset, pending register
state and rejection of malformed states and unsupported headers.

## Mapper 118 (TxSROM)

`mapper118-tests` checks the [TxSROM wiring](https://www.nesdev.org/wiki/INES_Mapper_118)
with 128 and 256 KiB CHR ROMs. MMC3 CHR A17 selects the CIRAM page before
CHR bank wrapping. Coverage includes all 16 independent page combinations,
paired pages, CHR inversion, attributes, debugger reads, ignored mirroring
writes, PRG banking, IRQ timing, RAM protection, trainers and state rollback.
The loader supports iNES and NES 2.0 submapper 0, up to 512 KiB PRG ROM,
up to 256 KiB CHR ROM and optional 8 KiB work RAM or battery RAM.
Four-screen boards, CHR RAM and mixed PRG RAM are unsupported.

## Mapper 10 (Nintendo MMC4)

`mapper010-tests` checks [MMC4](https://www.nesdev.org/wiki/MMC4) PRG banking,
mirroring, CHR protection and every pattern address for all four pairs of
latch states. Both pattern tables decode eight addresses per trigger. The
triggering read uses the old bank. The MMC2 sprite regression also exercises
MMC4 with Unlimited Sprites enabled and disabled.

[FxROM](https://www.nesdev.org/wiki/FxROM) accepts power-of-two sizes from
32 to 256 KiB PRG and 8 to 128 KiB CHR ROM. NES 2.0 submapper 0 must declare
8 KiB of RAM or NVRAM. Legacy iNES defaults to 8 KiB, with persistence selected
by the battery bit. The Famicom Wars 0.99 translation (CRC32 `324EDB22`)
omits that bit and uses the [original cartridge's battery configuration](https://nescartdb.com/profile/view/1633/famicom-wars).
Tests cover state restoration, invalid images, trainer loading and battery size.

## Mapper 15 (K-1029 and K-1030P)

`mapper015-tests` covers the [four PRG modes](https://www.nesdev.org/wiki/INES_Mapper_015),
horizontal and vertical mirroring, CHR write protection, reset, save states and
header validation. Synthetic iNES and NES 2.0 images exercise all 256 register
values with power-of-two PRG sizes from 16 KiB to 1 MiB. The original boards
have 8 KiB of CHR RAM writable only in modes 1 and 2.

Legacy iNES images with a battery or trainer get 8 KiB of PRG RAM and writable
CHR RAM in every mode. Trainers load at $7000. Only battery-backed RAM is
exported to saves. The tests cover these layouts and truncated RAM states.

| Local image | CRC32 after the iNES header | Compatibility behavior |
| --- | --- | --- |
| Bio Hazard | `BABE5C1C` | Allow early PPU register writes and synchronize the NMI return bank on PRG switches. |
| Doraemon (Neokid 1.1) | `D6E3A5F9` | Use all 16 PRG banks after the trainer despite the 12-bank header. |
| Phantasy Star 2 | `ABE469AD` | Writes to $80F9 and $80FB select mirroring while preserving the PRG bank. |
| Pokemon Gold | `7D60E97F` | Enable volatile PRG RAM and unrestricted CHR writes despite missing flags. |

Run `./build-headless/bin/mapper015-tests.exe --bio-hazard '<Bio Hazard.zip>'`
to inject an NMI between switching from bank 1 to 0 and updating $0345.
The interrupt must return to $8035 in bank 0. With the stale bank, the CPU
executes a JAM opcode at $FF48 and stops at $FF49.

To run the optional multicart smoke test with a local ROM or ZIP, use
`./build-headless/bin/mapper015-tests.exe '<mapper15.nes>'`.

## Mapper 16 (Bandai FCG)

`mapper016-tests` covers the [FCG and LZ93D50 register windows](https://www.nesdev.org/wiki/INES_Mapper_016/Submapper_table),
banking, mirroring, direct and latched IRQ counters, and save states.
NES 2.0 submappers 0, 4 and 5 use the declared memory layout. Deprecated
submapper 1 selects the [X24C01](https://www.nesdev.org/wiki/INES_Mapper_159).
Legacy iNES uses both windows and assumes X24C02 when the battery flag is set.
Four specific translated dumps override the legacy EEPROM selection by CRC.

The serial tests check ACK, page boundaries, repeated START, sequential reads,
open bus, battery size and restoration in the middle of a transfer. Writes
commit at STOP without simulating the chip's internal programming delay.
Datach and WRAM boards use different mappers and are outside this test.

## Mapper 64 (Tengen RAMBO-1)

`mapper064-tests` covers the three switchable PRG windows, split and paired
CHR banks, inversion, mirroring, header validation and save states. IRQ tests
exercise the A12 filter, CPU divider, delayed assertion, acknowledgement and
[latch updates during an IRQ](https://forums.nesdev.org/viewtopic.php?start=90&t=19565)
used by Rolling Thunder.
The [RAMBO-1](https://www.nesdev.org/wiki/RAMBO-1) model follows the
[A12 measurements](https://forums.nesdev.org/viewtopic.php?p=245904) and
[CPU timing observations](https://forums.nesdev.org/viewtopic.php?t=19565).
Exact timing across all CPU/PPU alignments still needs hardware verification.

## Mapper 68 (Sunsoft-4)

`mapper068-tests` exercises PRG and CHR banking, RAM enable and open bus,
battery import, all four mirroring modes in CIRAM and CHR-ROM, attribute
fetches, read-only nametables, state restoration and malformed images.
The [Sunsoft-4](https://www.nesdev.org/wiki/INES_Mapper_068) implementation
supports power-of-two PRG and CHR ROMs up to 256 KiB each and optional
8 KiB work RAM. Legacy iNES defaults to 8 KiB of RAM. NES 2.0 submapper 1
models the internal cartridge up to 128 KiB with an empty external slot.
External data cartridges and their licensing timer are not emulated.
Trainers, four-screen mirroring, CHR RAM and mixed PRG RAM are unsupported.

## Mapper 52 (MMC3 multicart)

`mapper052-tests` covers MMC3 inner and outer PRG/CHR banking, register
locking, RAM permissions and battery data, save states and header validation.
An optional ROM path checks menu selection and save/load over 600 frames,
and verifies CHR normalization for legacy Mario 7-in-1 CRC 68FE207F.
NES 2.0 mixed CHR-ROM/CHR-RAM submappers are not supported.

## Mapper 83 (Cony single-game boards)

`mapper083-tests` covers 1 KiB and 2 KiB CHR variants, PRG modes, mirroring,
scratch registers, CPU/PPU-clocked IRQs, state restoration and header checks.
An optional ROM path exercises World Heroes 2 for 900 frames with save/load.
NES 2.0 submappers 2 and 3 and mapper 264 are not supported.

## Mapper 88 (Namcot 108/118)

`mapper088-tests` checks the [Mapper 88 wiring](https://www.nesdev.org/wiki/INES_Mapper_088)
with synthetic iNES and NES 2.0 submapper 0 images. Supported capacities are
32, 64 or 128 KiB PRG-ROM and power-of-two CHR-ROM sizes from 8 to 128 KiB.
The last 16 KiB of PRG stays fixed. Two aligned 2 KiB CHR windows cover
`$0000-$0FFF` and four 1 KiB windows cover `$1000-$1FFF`. PPU A12 drives
CHR A16 on 128 KiB images. Smaller images mirror the available CHR banks.
Tests cover the mirrored register pair, fixed H/V mirroring, ROM protection,
pending register selection and rejection of malformed headers and states.

The optional ZIP test presses Start, checks video at frame 600 and compares
the serialized state after replaying 60 frames from the same snapshot.

```sh
mapper088-tests "Dragon Buster II - Yami no Fuuin (J) [T+Eng1.0_PentarouZero].zip"
```

## Mapper 91 (HK-SF3)

`mapper091-tests` covers PRG and CHR banking, outer banks, register mirrors,
unfiltered PPU A12 IRQ edges, state restoration and NES 2.0 header validation.
The optional ROM argument runs a 600-frame smoke test with save/load. This
implementation supports submapper 0; submapper 1 is rejected.

## Mapper 99 (Vs. System)

`mapper099-tests` uses synthetic iNES and NES 2.0 images to check bit 2 of
`$4016`, controller strobe independence, four-screen nametables, empty sockets,
ROM protection, reset, state restoration and truncated images. It covers
8–40 KiB of PRG in 8 KiB steps, including the padded 48 KiB iNES layout for
Vs. Gumshoe, and 8 or 16 KiB of CHR-ROM. The mapper exposes 2 KiB of mirrored
work RAM for Vs. images, including old iNES headers without a RAM size.

Two legacy single-side iNES dumps use 2 KiB of shared RAM and simulated
responses on release of OUT1. Balloon Fight (CRC `D699AE69`) uses startup
and frame acknowledgements. Baseball (CRC `F11649E5`) uses a single CHR
image, interleaved input data and a simulated ready signal after about three
seconds. These approximations run one CPU. They do not emulate a second
screen or validate multiplayer timing.

Pass either or both ZIP paths to `mapper099-tests` to run 1,800 frames per
image with a save/load round trip and sample the video every 30 frames.
A second run checks video after inserting a coin with Select and pressing
Start on controller 1.

## Vs. UniSystem

`vs-system-tests` checks legacy Mario profiles, NES 2.0 header priority, both
coin contacts, service and DIP bits, player wiring, serial gun input, the
coin meter, RAM, RGB output, 2C05 registers and switching back to a home NES.
It also exercises Vs. MMC1, Sunsoft-3, VRC1 and Namco 108 boards. These
tests use synthetic ROMs. They do not contain or boot Vs. Super Mario Bros.

Optional paths to local NES or ZIP files run the same core through a coin,
save/load and Start sequence. The test allows the Konami startup checks to
finish before inserting a coin. A multicolor frame is a smoke test only.

| Local image | Payload CRC32 | Board | Observed after Start |
|---|---|---|---|
| The Goonies | `74F713B4` | Vs. VRC1 | First stage |
| Stroke & Match Golf | `9768E5E0` | 99 | Golf course |
| Vs. Castlevania | `FFBEF374` | UxROM | First stage |
| Vs. TKO Boxing | `52C501D0` | Namco 108 | Training screen |

Legacy board corrections apply in memory. An explicit NES 2.0 Vs. header
selects the PPU and cabinet hardware. The panel settings are operator
preferences and remain independent of emulated register save states.
Create new Vs. states after upgrading from the initial mapper-only build.

Hardware references include [NESdev Vs. System](https://www.nesdev.org/wiki/Vs._System),
[NES 2.0](https://www.nesdev.org/wiki/NES_2.0), [RGB palettes](https://www.nesdev.org/wiki/PPU_palettes),
[Mesen cartridge metadata](https://github.com/SourMesen/Mesen2/blob/master/UI/Dependencies/MesenNesDB.txt)
and [MAME cabinet definitions](https://github.com/mamedev/mame/blob/master/src/mame/nintendo/vsnes.cpp).

## Mapper 210 (Namco 175/340)

`mapper210-tests` covers PRG and CHR banks, mirroring, RAM protection,
battery data, state restoration and NES 2.0 header validation. An optional
ROM path runs a 600-frame smoke test for the legacy Mortal Kombat 2 dump
(CRC 60BFEB0C), whose mapper 210 header is corrected to mapper 90.

## Mapper 34 (BNROM and NINA-001/002)

`mapper034-tests` checks [Mapper 34](https://www.nesdev.org/wiki/INES_Mapper_034)
with generated iNES, NES 2.0 and UNIF images. Both boards use fixed horizontal
or vertical mirroring and switch PRG in 32 KiB units. Reset selects PRG bank 0.

- BNROM (submapper 2) has AND bus conflicts, no work RAM, and fixed 8 KiB
  CHR-RAM or CHR-ROM. A BNROM UNIF image without CHR chunks uses CHR-RAM.
- NINA (submapper 1) has 8 KiB of volatile PRG-RAM. Writes at `$7FFD-$7FFF`
  select PRG and two independent 4 KiB CHR-ROM banks. RAM retains the full
  byte written. The loader accepts up to 128 KiB PRG and 64 KiB CHR.
- With submapper 0 or legacy iNES, CHR-ROM over 8 KiB selects NINA.
  Only two exact legacy images use special mappings. CRC32 `2B95E895`
  (Dragon Ball translation, including trainer) switches PRG at `$8000`
  and CHR at `$7FFE/$7FFF`. CRC32 `54D98B79` (Titanic 1912) uses 32 PRG
  banks without conflicts and 8 KiB battery RAM.

Tests cover register readback, both CHR windows, reset, invalid headers,
truncated data and atomic rejection of malformed save states.

## Mapper 27 (World Hero VRC4)

`mapper027-tests` verifies cartridge dispatch, direct A0/A1 register decoding,
9-bit CHR banking, mirroring, IRQ, state restoration and header validation.
An optional ROM path exercises World Hero for 900 frames with save/load.

## Mapper 17 (FFE Super Magic Card)

`mapper017-tests` covers [Mapper 17](https://www.nesdev.org/wiki/INES_Mapper_017)
in [Super Magic Card play mode](https://www.nesdev.org/wiki/Super_Magic_Card).
The loader accepts power-of-two PRG sizes from 32 to 512 KiB, CHR images
from 8 to 256 KiB and an 8 KiB fallback when CHR data is absent. Initial
PRG mapping uses the last four 8 KiB banks. Tests exercise PRG and CHR
banking, writes to unprotected pages, nametables, banked work RAM, CPU
and PPU A12 interrupts, reset and state restoration. Snapshots include
modified 1 KiB pages. Work RAM is volatile, including legacy iNES images
with a battery flag. The copier BIOS, disk drive and parallel port are
outside the scope of game loading.

Optional 512-byte trainers run from `$7000`, `$5D00`, `$5E00` or `$5F00`
for NES 2.0 submappers 0 through 3 respectively. The default tests execute
a generated trainer at each address. An optional ZIP argument checks
video during startup and replays 60 frames from a snapshot at frame 720.

```sh
mapper017-tests "Dragon Ball Z III - Ressen Jinzou Ningen (J) [T+Eng].zip"
```

## Mapper 23 (VRC2b/VRC4)

`mapper023-tests` exercises the VRC2b latch and open bus, VRC4 banks,
mirroring, IRQ cycle/scanline modes, acknowledgment, RAM and battery state,
including save/load and both register wirings through real cartridge headers.
The iNES/submapper 0 fallback is a VRC4-compatible superset with combined
VRC2b/VRC4f and VRC4e decoding and 8 KiB RAM for legacy iNES images. NES 2.0
submapper 1 selects VRC4f, 2 VRC4e, and 3 VRC2b with the 350926-style 1-bit
latch. NES 2.0 declares zero, 2 KiB or 8 KiB PRG RAM/NVRAM for VRC4; mixed RAM
and NVRAM and PRG RAM on VRC2b are rejected. ROM sizes must be powers of two,
up to 256 KiB PRG and 512 KiB CHR (256 KiB CHR for VRC2b). Trainers and
unsupported RAM/submapper configurations are rejected. The VRC4-compatible
superset cannot reproduce every VRC2-only behavior without submapper metadata.
Existing mapper 23 save states use an older payload and are incompatible.
Physical-cart validation and gameplay testing with Contra/Gryzor remain pending.

```powershell
cmake --build build-headless --target mapper023-tests
ctest --test-dir build-headless -R '^mapper023$' --output-on-failure
```

## APU frame timing

`apu-frame-timing` checks the third half-frame clock in four-step NTSC and PAL,
the NTSC frame IRQ clear on each CPU phase, repeated assertions, IRQ inhibit,
and serialization while a clear is pending. `state-rollback-timing` also
restores a pending clear through a complete console save state. The NTSC
AccuracyCoin checks pass for the four-step sequence and frame IRQ; PAL IRQ
clear and inhibit behavior have not been validated against hardware here.

```powershell
cmake --build build-headless --target apu-frame-timing-tests
ctest --test-dir build-headless -R '^apu-frame-timing$' --output-on-failure
```

`apu-dmc-reload` checks the NTSC DMC power-on timer phase by writing `$4010`
on the first reload cycle and one cycle later. It observes the resulting
reload DMA request without relying on audio output. `cpu-bus` also checks
subsequent reload cadence at all 16 NTSC rates and both clock phases. PAL's
initial timer phase remains unchanged and has not been hardware validated.

The same test covers restarting an NTSC sample with a filled buffer one to
three cycles before it empties, on both clock phases. It verifies that the
pending reload waits for activation and restores snapshots before and after the
request. Earlier builds may reject a state saved during the activation delay
before the request exists; PAL behavior is unchanged.

`dmc-abort` checks the NTSC DMC stop windows: a full fetch already scheduled,
the one-cycle aborted halt, suppression when that halt lands on a CPU write,
and both the short and extra full DMA after a non-looping one-byte sample.
It also restores APU snapshots while the abort is armed and pending. The
abort flags share unused bits in the serialized DMC load-delay byte; earlier
builds may reject states saved during those rare windows. PAL abort behavior
is not covered by this implementation.

## AccuracyCoin baseline

`accuracycoin-runner` is an optional headless diagnostic, not part of CTest.
It requires the 147-test ROM with SHA-256
`9332c3735dd7dea2f4711e670d6478d8b0085edeacdd4f9f300fb04a8bbe3f88`
and checks its full-file CRC32 and size before running. It simulates Start
at a fixed time, runs 150 million CPU steps, verifies the ROM's final counts,
and prints every test and its result against `accuracycoin-baseline.tsv`.
The baseline is 93 passes before the bus changes; a failed AccuracyCoin test
does not make the runner fail, but a previously passing test becoming a failure
does. Exit code 2 means an invalid input or incomplete run. Save output to a
file to compare individual codes, which can change even if PASS/FAIL does not.

```sh
cmake --build build-headless --target accuracycoin-runner
build-headless/bin/accuracycoin-runner roms/AccuracyCoin.nes tests/accuracycoin-baseline.tsv
```

`cpu-bus` exercises controller open-bus bits, the $4015 status read, peeks,
Zapper input and an indexed CPU dummy read. The DMC DMA interaction with the
CPU's internal bit 5 is tracked separately from the external bus for NTSC DMC
sample reads and `$4015`; the AccuracyCoin ROM exercises that distinction.
Additional OAM DMA interactions and PAL DMC behavior remain unvalidated.
It also checks that a pending DMC transfer waits for both writes of an INC,
that OAM DMA waits for the second write of INC $4014 in NTSC/PAL, and that
NTSC DMC reload requests use the put phase at all 16 rates and both initial
clock phases. A reload on CPU reads must halt for four cycles and then resume.
The initial load is checked at both clock phases, along with a DMC/controller
bus conflict and a control case without conflict.
`oam-dma-register` checks internal APU/controller activation during OAM DMA,
including a mirrored source page, an inactive $40xx source, a RAM/controller
bus conflict, the data bus after a put, and the five stored attribute bits in
primary OAM. `state-rollback-timing` compares OAM DMA output using those
stored attribute bits after state restore.
The SHA, TAS, SHY and SHX tests cover a DMC halt at the indexed dummy read,
a halt on the preceding cycle, no DMA, page crossing and interrupted restore.
`cpu-cycle` checks CPU read/write cycle prediction across all 256 opcodes in
the existing scenarios, including interrupt polling and mid-instruction loads.
It also checks sampled and unsampled controller strobes on both ports; the
AccuracyCoin ROM exercises real CPU read-modify-write strobes in both phases.
Console states now use `R2NW` (NTSC) or `R2NX` (PAL), preserving the internal
bus bit, strobe
output and both controller shift latches while leaving live button input with
the host. Previous formats are rejected; older builds cannot read the current
formats. `state-rollback-timing`
checks restoration of a pending strobe and controller shift position, and
restoration during the initial DMC load delay and a DMC/OAM DMA overlap. DMC DMA timing and register conflicts
remain incomplete; PAL retains the previous DMA approximation.
`ppu-decay` also covers a PPUSTATUS read immediately before VBlank, including
debugger peeks and restoring the pending suppression from a PPU snapshot.
This does not cover all NMI timing cases.
`ppu-sprite-overflow` also checks sprite X startup when rendering is enabled
or disabled at dot 339, including restoration immediately after that dot.
It does not establish complete sprite shifter behavior during rendering toggles.
It also checks 8x16 to 8x8 sprite size changes before and after the first
pattern fetch, with and without vertical flip.

When available in `nestest/blarg`, the five individual Blargg interrupt ROMs
run as `cpu-interrupt-rom-*` tests. The runner reads the on-screen result from
the nametable. Run `ctest --test-dir build-headless -R cpu-interrupt` for the
ROMs and synthetic tests. The synthetic cases vary the first asserted IRQ
cycle for a branch that falls through, branches within a page, or crosses a
page. Only the last case samples IRQ again on cycle 3. See the
[Blargg timing tables](https://github.com/christopherpow/nes-test-roms/blob/master/cpu_interrupts_v2/source/5-branch_delays_irq.s).

`cpu-interrupt` tests the three NTSC PPU-dot phases of VBlank NMI sampling,
including save/load with a PPU edge pending, NMI edges during BRK and IRQ, stacked PC/B, late NMI,
CPU restore during the sequence, rejection of an old `R2NK` state, and IRQ
latency for CLI, SEI, PLP and RTI. Other CPU/PPU alignments, NMI suppression,
PAL sampling and DMC arbitration remain incompletely validated. The current `R2NW`/`R2NX` states are not readable by
older builds; this build rejects all earlier console state formats.

## ROM and ZIP input validation

`rom-file` generates stored and DEFLATE ZIPs, with and without data descriptors,
and checks cartridge loading. It rejects every truncation of a generated ZIP,
inconsistent headers, invalid offsets and sizes, oversized ROM declarations,
encryption, unsupported methods, multi-disk archives, corrupt data and CRC
mismatches. It checks that a rejected ZIP preserves the active console state and
that an oversized direct ROM is rejected. `sdl3-integration` also verifies the
application's failed-load path. These checks are not exhaustive fuzzing or a
proof of safety against every malformed input.

`state-security` checks selected invalid CPU, PPU and APU save-state fields and
console rollback. For sanitizer commands, current results and remaining audit
items, see [SECURITY_REVIEW.md](SECURITY_REVIEW.md).

`state-rollback-timing` captures an MMC3 console during a CPU instruction,
both phases of OAM DMA, a DMC DMA stall and visible rendering. It injects
truncations and invalid CPU, DMA, PPU, APU and mapper fields, then compares
rollback and subsequent execution with a control. It also checks pending audio,
frame completion, the CPU IRQ line and the transferred OAM bytes. These are
selected scenarios, not exhaustive coverage of DMA arbitration or all states.

`hostile-state` applies a deterministic set of 1,200 mutations to CPU, PPU,
APU and MMC3 state fields, runs accepted inputs with rendering and unlimited
sprites enabled and checks rollback of rejected inputs. It is a bounded smoke
test, not coverage-guided fuzzing. See [SECURITY_AUDIT.md](../SECURITY_AUDIT.md)
for findings and remaining scope.

`mapper-state-security` checks invalid and truncated states for mappers 23,
40, 66, 71, 90, 187 and 189. It verifies mapper rollback, reachable mapper 23
states and console rollback after a corrupted mapper 23 flag. Other mapper
state tests are covered by their individual suites. See the root
[save-state audit](../STATE_SECURITY_AUDIT.md) for scope and limitations.

ZIP loading reads the central directory and checks the selected entry without
writing its filename or content to disk. ROMs are limited to 64 MiB and ZIPs to
128 MiB; ZIP64 and multi-disk archives are intentionally unsupported.

# Mapper 1 regression tests

Generated ROMs cover PRG/CHR modes and boundaries, serial bit order and fifth-write
address selection, consecutive writes (including real INC/RRA instructions with
and without CPU overclock), reset bit 7, first writes at cycles 0/1 and counter
wrap, dynamic/fixed mirroring, fixed PRG, CHR-RAM/ROM board variants and isolated
PRG RAM banks. Invalid configurations, truncated images/states and corrupt serial
registers are rejected. Console tests verify rollback after failed loads and the
CPU open-bus latch, including side-effect-free debugger reads.
NMI tests cover edges on all four cycles of STA, a real PPUCTRL-triggered edge
during VBlank, the subsequent RAM shadow store, and pending-NMI state restore.
An edge on the last cycle must wait until the following instruction has run.

```powershell
cmake --build build --target mapper001-tests -j 4
ctest --test-dir build -R '^mapper001$' --output-on-failure
```

Optionally pass a game ROM/ZIP as the second argument to `bin/mapper001-tests.exe`.
This boot smoke test runs 15,000,000 CPU cycles and checks continuing NMI entries
and visible video. Pugsley's Scavenger Hunt (`063E5653`) reached its opening
credits in 503 frames with 484 NMI entries after the CPU polling fix. This does
not establish complete gameplay compatibility or change the game's rating.
A separate 45,000,000-cycle run was visually checked at the title screen.
Timing reference: https://www.nesdev.org/wiki/CPU_interrupts

MMC1 supports power-of-two PRG sizes up to 512 KiB and CHR-ROM up to 128 KiB or
8 KiB CHR-RAM. CHR capacities up to 8 KiB leave the extra bank lines available
for SNROM/SOROM/SUROM/SXROM, including their CHR-ROM variants. SZROM uses CHR.4
for its two RAM banks. NES 2.0 PRG-RAM and PRG-NVRAM declarations are stored
separately, with a supported combined capacity of 0/8/16/32 KiB. Automatic
battery-file persistence is implemented for MMC1 as described below. Ambiguous iNES headers retain the old
8 KiB default; specify RAM sizes explicitly for SOROM/SXROM/SZROM.

MMC1 battery tests run as part of `mapper001`. `Mapper::getBatteryData()` /
`setBatteryData()` expose only NVRAM in physical bank order; default methods
in `Mapper.cpp` expose no persistent memory unless a mapper overrides them. MMC1 stores
volatile RAM first and NVRAM after it, including the second battery-backed
chip of mixed SOROM/SZROM configurations. Legacy iNES declarations of 16 KiB
with battery are interpreted as 8 KiB volatile + 8 KiB persistent; NES 2.0
retains its explicit split. All-NVRAM SXROM preserves A13/A14 bank order.

`BatterySave` handles raw files and size validation without mapper knowledge.
`NES` attaches persistence when inserting a cartridge, using a configurable
directory (default `battery/`, relative to the working directory); an empty
directory disables file persistence. Standalone `Cartridge` construction
does not load files until `loadBattery(directory)` is called. Files are named
`<ROM CRC32>.sav`; the existing ROM hash excludes the iNES header and is based
on extracted contents for ZIPs. Changing ROM content creates a different identity.

Battery data is loaded before connecting the cartridge. Changed bytes are
flushed on replacement/unload, normal console/cartridge destruction, or an
explicit `flushBattery()`. There is no periodic save during play in this batch.
Unchanged memory creates no file and existing unchanged files are not rewritten.
The file is written to a neighboring temporary path and replaces the destination
only after a successful complete write. Windows uses `MoveFileExW` with replace;
other platforms use rename. This is not a guarantee against hardware power loss.
Incorrect sizes or unreadable files leave emulated memory untouched, log an
error, and disable automatic overwrite of that file for the current cartridge.
The interface reports the failure. Recognized MMC5 layouts offer explicit import
with a backup; otherwise keep/correct the file and reopen the ROM to retry loading.
Write failures prevent the interface from replacing/unloading the active session
with new progress. Exit reports the failure before normal shutdown.

Battery and snapshots are separate. A snapshot restores emulated NVRAM but
does not immediately write it to disk; the next normal flush persists the
current NVRAM, including changes from snapshots/rewind. MMC1 payload layout is unchanged.
Synthetic tests cover iNES Zelda-like headers, mixed SOROM/SZROM, SXROM bank
order, reset, new console sessions, rename/reload, lifecycle flush with retained
cartridge references, no-battery games, truncation/oversize and failed replacement.
Tests use unique directories under the fixture directory, not real game saves.
Manual test: save within Zelda, close normally, reopen the ROM and check the
game's own file-selection screen without loading a save state.

Submapper 5 has fixed 32 KiB PRG and submapper 7 uses header H/V mirroring.
Deprecated submappers 1/2/4 require matching memory sizes. Unsupported EEPROM
submapper 6, MMC1A submapper 3 (mapper 155), unknown variants and incompatible
memory capacities are rejected instead of approximated.

The mapper payload includes a bit recording whether there has been a CPU write,
including cycle zero. Derived PRG banking is recomputed on load. The console
accepts only `R2NU` (NTSC) and `R2NV` (PAL). ROM identity is checked before
changing components, and DMA boolean bytes must be 0 or 1. Earlier states are
rejected for every mapper; older builds cannot read the current formats.
Any failed console load restores its previous serialized state.

`reset()` is the emulator's deterministic complete initialization. Its MMC1
Control value `0x1E` is not a hardware power-up guarantee. A serial bit-7 reset
preserves CHR mode and mirroring while selecting PRG mode 3. Neither reset
clears PRG RAM. Game compatibility ratings are not inferred from these tests.

# Shared battery persistence — Mappers 1, 4, 5 and explicit 9 extensions

```powershell
cmake -S . -B build -DFETCHCONTENT_UPDATES_DISCONNECTED=ON
cmake --build build --target battery-tests -j 4
ctest --test-dir build -R '^(battery|mapper001)$' --output-on-failure
```

`battery` complements the MMC1 tests with MMC3 (8 KiB) and MMC6 (1 KiB),
MMC5 mixed 8/32 KiB chip profiles and internal ExRAM, and explicit MMC2 external
RAM. It checks import size/atomicity, reset preservation, physical mapping,
volatile exclusion, real files, new console sessions and snapshot configuration.
Header tests include NES 2.0 sizes, iNES compatibility profiles and invalid MMC2 RAM.
MMC6/StarTropics requires NES 2.0 submapper 1 with 1 KiB NVRAM for the precise
MMC6 path. Legacy iNES remains the existing MMC3 interpretation; no CRC-based
MMC6 autodetection was added. All ten synthetic regression suites, including
`battery`, passed after this expansion, and the application was rebuilt.

For MMC5, PRG-NVRAM is the first chip and volatile RAM the second on mixed
profiles. iNES with battery and explicit 16/64 KiB splits these in half. With
no explicit byte-8 size, the existing 64 KiB superset is kept as 32 KiB NVRAM
plus 32 KiB volatile RAM. NES 2.0 preserves its explicit capacities. The chip's
internal 1 KiB ExRAM is battery-backed when the cartridge has battery or PRG-NVRAM;
`Configuration::batteryBackedExRam` also allows explicit internal-only battery.
Raw battery files concatenate PRG-NVRAM in physical order and 1024 ExRAM bytes.
An MMC5 save containing PRG-NVRAM alone fails the exact-size check and is
preserved; no implicit conversion is made. The interface can explicitly import
recognized 8/16/32/64/128 KiB PRG-NVRAM layouts, with or without appended ExRAM.
Missing ExRAM and additional target banks are initialized to zero. Reducing the
capacity is allowed only when discarded bytes are zero or repeat retained banks;
distinct discarded data is rejected. The source is read again before import,
copied to `.sav.bak` (or a free numbered suffix), then replaced atomically.
Declining import leaves the file untouched and automatic overwrite disabled.
Tests cover these conversions, stale proposals, exact backup contents and reload.
References: [ExROM](https://www.nesdev.org/wiki/ExROM),
[ExRAM battery research](https://www.nesdev.org/wiki/Talk:MMC5).

Standard NES Punch-Out!!/PxROM has no battery-backed RAM. Mapper 9's optional
8 KiB external RAM is an explicit board extension, not an automatic game-save
feature for the original game or a complete PlayChoice-10 implementation.
References: [MMC4 comparison with MMC2](https://www.nesdev.org/wiki/MMC4),
[external RAM circuit, including PlayChoice Punch-Out!!](https://www.nesdev.org/wiki/PRG_RAM_circuit).

The original lifecycle policy is unchanged: no periodic writes, flush only on
explicit request, cartridge replacement/unload or normal destruction. Battery
files remain separate from snapshots. R2NJ introduced MMC5 battery-backed ExRAM
configuration and MMC2 external RAM type; current R2NK additionally records
cartridge identity and OAM DMA state. Tests restore an active DMA after it has
completed and compare the subsequent console state, reject different ROMs and
mappers with matching capacities, and check rollback on malformed states.
Older snapshots are intentionally rejected; existing MMC1 battery files are unchanged.
Manual gameplay validation is pending for the new mappers; Zelda/MMC1 passed
the user's manual persistence test before this expansion.

# Mapper 5 regression tests — batches 1 through 7

Second-review R1 coverage checks documented initial memory modes for both
MMC5 and MMC5A: read-only CPU ExRAM, blocked nametable access, protected
WRAM, explicit unlock in either order, and memory preservation on reset.
The test fails before the initial-value fix, which retained R2NI at that stage.

Implements findings 1 through 9 and 11 through 14 in [Mapper005Review.md](Mapper005Review.md),
with the hardware uncertainties documented in that review. Battery-file
persistence was added subsequently; see the shared battery suite below.
Generated ROMs and direct mapper tests cover all four CHR bank sizes, the A/B
register windows, all byte values and upper-bit combinations, independent
capture of `$5130`, changes of CHR mode without rewriting banks, CHR capacity
wrapping, CHR-ROM protection and CHR-RAM read/write agreement.

Background, sprite and CPU reads now have explicit contexts. Tests cover
8x8 versus 8x16 sprites, last-written-set PPUDATA selection, PPUMASK gating,
fully decoded PPUCTRL/PPUMASK addresses and their ignored mirrors. Real
PPUDATA reads verify selection through the PPU, Bus and Cartridge layers.

Extended-attribute tests check per-tile ExRAM latching for all four nametables
and sources (both CIRAM pages, ExRAM and fill), all palettes, live `$5130`,
4 KiB banks independent of CHR mode, PPU address bit 12 being ignored,
capacity wrapping and restoration of normal attributes when substitutions
are disabled. CPU, sprite and peek reads must not replace the tile latch.
The pattern viewer must leave the serialized mapper state unchanged.

ExRAM permission tests exercise every byte of the 1 KiB memory in all four
modes, both in-frame and outside a frame. CPU reads in modes 0/1 preserve open
bus; CPU writes require in-frame activity. Mode 2 permits CPU reads/writes;
mode 3 permits reads only. Nametable reads/writes use ExRAM only in modes 0/1;
modes 2/3 return zero and ignore writes. All four nametables and their `$3000`
mirrors are checked, along with real PPUDATA access during blanking and write
permission after restoring in-frame state and after activity timeout.
Out-of-frame CPU writes in modes 0/1 are deterministically ignored: NesDev
allows ignored/corrupted outcomes, so preservation is an emulator policy,
not a hardware guarantee. Batch 4 preserved R2NF; batch 5 introduces R2NG.

Combined debugger tests compare the entire serialized console before/after
CPU queries through Bus and NES, CHR/nametable peeks and both pattern viewers,
while an IRQ is active, an extended tile is latched and a partial scanline
sequence exists. The sequence must still trigger on its remaining reads.
A synthetic ROM also checks pixels rendered with normal background set B,
extended CHR/palette with CIRAM, and extended attributes with fill mode.

State tests cover ten-bit bank values independently of the pending `$5130`
latch, mode changes after restore, truncated payloads, invalid CHR controls
and registers, console rollback, CHR-RAM suffix alignment and rejection of
old console formats. `R2NH` stores each MMC5 CHR register as two little-endian
bytes. The old trailing fetch-budget byte is replaced by three bytes:
observed PPUCTRL.5, observed PPUMASK.3/.4 and the last-written-set selector.
These controls are validated and restored, including a disabled mask and
last-written B. The extended tile latch is restored between tile and pattern
fetches; the per-call read context is transient and returns to CPU on load.

Batch 5 extends semantic checks to all implemented mapper controls, detector
coherence and split state. Truncations across control/memory/tail boundaries,
invalid modes/protection/fill/IRQ bytes, impossible detector addresses and
incoherent split coordinates must fail without changing the mapper. Console
tests also reject semantic errors and verify full rollback. PRG bank bytes,
memory and other unrestricted register values remain legal. MMC5 16-bit
words now have explicit little-endian encoding throughout the payload.

Vertical split tests cover left/right regions, thresholds 0/1/8/31, 34 fetch
positions, scroll values 0/7/8/239/240/255 and vertical wrapping, palettes,
CHR capacity wrapping and the bank's independence from CHR mode/$5130.
ExRAM modes and PPUMASK gate substitutions; non-split mode-1 tiles retain
extended attributes. Real PPU pixels are checked for fine X 0/3/7, displaced
normal scroll and independent split scrolling. An active split snapshot
must reproduce identical future pixels and serialized console state.

The implemented commercial CL wiring preserves PPU fine Y; alternate SL
wiring and electrical pin-92 control are unsupported. Rendering supplies
target tile coordinates, including next-line prefetch, to the mapper; this
is not a reconstruction of split counters from arbitrary bus waveforms.
Mid-frame rendering enable uses nominal screen position, without claiming
hardware glitch fidelity. A tile-fetch phase distinguishes nametable data
from attributes even with unusual PPU coarse Y. R2NG appends ten bytes to
the mapper payload: split control/scroll/bank, signed line (-1 as FFFF),
Y, column, active-tile selector and 16-bit tile offset. Audio remains deferred.

Batch 6 validates power-of-two PRG (16 KiB..1 MiB) and CHR-ROM (8 KiB..1 MiB),
or the existing 8 KiB CHR-RAM extension. It rejects unsupported submappers,
four-screen, incompatible RAM declarations and truncated ROM/trainer data.
NES 2.0 explicitly controls RAM/NVRAM capacity, including zero; iNES uses
explicit byte-8 sizes or the legacy 64 KiB compatibility superset when absent.
Tests also exercise exponent-encoded ROM sizes and direct-constructor rejection.

WRAM profiles cover zero, single 8/32 KiB, dual 8 KiB, dual 32 KiB and single
128 KiB memory, plus mixed RAM/NVRAM chips of 8/32 KiB. Bit 2 selects the chip
on commercial profiles, with open bus for missing chips; 128 KiB uses all four
bank bits. Tests exhaust register bytes and PRG modes, check low/high-window
aliases, protection and trainer installation without unlocking writes.
RAM/NVRAM classification now also controls file persistence, using only the
first NVRAM chip and battery-backed ExRAM. The second volatile chip is excluded.

Recognized register writes return the internal-access sentinel; holes remain
unhandled. The MMC5 exposes its authoritative CIRAM through PPU::getVram(),
so the raw viewer edits the memory actually used by nametables. Tests cover
both pages, mirroring and full console restore through that accessor.
The generic PPU buffer remains unused for MMC5 nametable service.

R2NH inserts twelve configuration bytes after the 22 audio-register bytes:
16-bit PRG/CHR bank counts and 32-bit RAM/NVRAM sizes, all little-endian.
The WRAM payload is sized to installed memory (0..128 KiB), followed by
ExRAM, CIRAM and the existing detector/split tail. Mismatched cartridge
capacities are rejected before reading RAM. No allocation size is trusted
from the state file. That R2NH mapper payload was 3172 bytes plus installed WRAM.

Batch 7 adds eight bytes before that configuration block in R2NI: revision,
GPIO control/latch/external input levels, a little-endian 16-bit counter,
running flag and pending timer IRQ flag. That payload was 3180 bytes plus WRAM.
R2NJ inserts a battery-backed ExRAM configuration byte after the twelve capacity
bytes, making the current payload 3181 bytes plus installed WRAM. A mismatch in
capacity, revision or ExRAM battery configuration rejects the load atomically.
`Configuration::revision` defaults to MMC5; the loader cannot infer MMC5A
from iNES/NES 2.0, so tests explicitly construct/inject the A revision.
There is no GUI revision selector or CRC override.

MMC5A tests cover timer byte writes, exact expiry, zero start, independent
scanline/timer acknowledge, GPIO direction/latch, external pin inputs and
the combinational /M2 function for peripheral addresses. There is no RAM
or external device installed at $5800-$5BFF. `expansionPins()` accepts an
explicit bus phase; no bus callbacks drive an external peripheral.
Input pins default to zero; undocumented status bits return zero. These
are deterministic policies. Forcing an active counter to zero stops it
without a new IRQ; that edge case has not been verified on hardware.
Console tests check timer expiry during DMA, debugger peeks, deterministic
future execution after restore, and cross-revision rollback.

`hardwareReset()` handles an explicitly supplied chip-reset event and
preserves all state whose reset is not documented, including pending video
IRQ, its target/counter/in-frame and memories. `reset()` and the console
reset command keep their previous complete deterministic initialization.
Analog M2-gap detection, pin contention/loads, external devices and audio
reset behavior remain outside this batch. No wall-clock pause triggers a reset.

IRQ tests cover pending versus enabled state, late enable, disable without
acknowledge, status acknowledge without counter reset, target zero, targets
1/119/239/240/255 and reset on the 241st detected scanline. The detector arms
after three equal `$2xxx` reads and clocks on the following read. Three empty
system M2 ticks clear in-frame without clearing pending IRQ; continuing PPU
reads retain activity. Non-read address changes, PPU writes, peeks and the old
scanline callback must not clock it. NMI vectors, exact-address PPUSTATUS,
PPUMASK transitions and OAMDMA exercise their documented reset conditions.
IRQ flags and detector limits are validated before committing mapper state.

Real PPU tests assert scanline-zero detection and IRQ timing at dot 4 for
both sprite sizes and background tables, all rendering mask combinations
and Unlimited Sprites on/off. Restoring between dots 3 and 4 must reproduce
the same console state and IRQ. PPU rendering read pulses are delayed one dot
from the existing logical fetch, and this pending address is serialized in
the PPU. CPU PPUDATA pulses are immediate. Extra sprite reads used only by the
Unlimited Sprites compositor do not emit hardware read pulses.

The mapper payload removes redundant IRQ-active state, stores IRQ booleans
as validated bytes, narrows idle count to a byte (0..3), and appends one byte
tracking PPU activity since the last M2 tick. The pending PPU read adds two
bytes to the PPU payload. CPU debugger reads of `$5204`, PPUSTATUS and the NMI
vectors must leave the mapper unchanged; actual bus reads exercise their
side effects. DMA is still handled by the existing console scheduler.

NesDev caveats are preserved in the review: its prose specifies the fourth
read/dot 4, unlike its simplified pseudocode. OAMDMA reset and immediate
PPUMASK-disable behavior still have hardware-verification qualifications;
these tests validate the chosen software model, not electrical measurements.

```powershell
cmake -S . -B build -DFETCHCONTENT_UPDATES_DISCONNECTED=ON
cmake --build build --target mapper005-tests -j 4
ctest --test-dir build -R '^mapper005$' --output-on-failure
```

Reference: https://www.nesdev.org/wiki/MMC5 (PPU monitoring, CHR banking,
extended attributes, fill mode and `$5130`).
Unknown low bits marked `?` in the NesDev write matrix are initialized to zero;
mode-transition checks assert only documented bits. The documented copy of
CPU D0 into internal bit 0 is preserved even in the larger bank modes.
These tests do not establish full MMC5 conformance or gameplay compatibility.
Manually retest Castlevania III and create new save states before continuing.

# Mapper 2 regression tests

Generated ROMs check all register values and PRG window boundaries for 1 through
256 banks, iNES and NES 2.0 submappers 0/1/2, AND conflicts against the current
switchable or fixed ROM bank, CHR-RAM, read-only CHR-ROM, fixed H/V mirroring,
save states and invalid/truncated images. Both linear and exponent/multiplier
NES 2.0 sizes are exercised, including 4 MiB PRG. No game ROM is required.

```powershell
cmake --build build --target mapper002-tests -j 4
ctest --test-dir build -R '^mapper002$' --output-on-failure
```

Mapper 2 accepts power-of-two PRG sizes from 16 KiB through 4 MiB and either
8 KiB CHR-RAM or 8 KiB CHR-ROM. NES 2.0 RAM declarations must match these
capacities; PRG RAM, CHR NVRAM and four-screen mirroring are unsupported.
Other mappers retain their existing eight-bit constructor limits; extended
sizes beyond those limits are rejected rather than silently truncated.

`Mapper002::reset()` selects bank zero for the complete initialization currently
performed by `NES::reset()`. This does not model the console's electrical warm
reset, which would require a separate system reset path. States retain the old
Windows five-byte layout (one bank byte plus four little-endian mirroring bytes).
Loading a truncated state, an out-of-range bank or a different hardware mirroring
mode fails without changing the mapper. Existing game ratings are not retested
by this synthetic suite.

# Mapper 3 regression tests

Generated ROMs exercise every register value at all PRG window boundaries for
16/32 KiB PRG and 8/16/32/64/128 KiB CHR-ROM, or 8 KiB CHR-RAM. Tests cover
iNES and NES 2.0 submappers 0/1/2, conflicts against the written PRG address,
physical CHR bank mirroring, read-only CHR-ROM (including PPUDATA), fixed H/V
mirroring, background/sprite reads, reset, legacy states and invalid images.
The Namcot variant has 2 KiB volatile PRG-RAM mirrored across $6000-$7FFF;
tests check all RAM addresses, trainer installation and state persistence.
Console tests verify RAM/bank restore and rollback after an invalid mapper load.

```powershell
cmake --build build --target mapper003-tests -j 4
ctest --test-dir build -R '^mapper003$' --output-on-failure
```

The default iNES/submapper 0 applies AND bus conflicts; NES 2.0 submapper 1
disables them and submapper 2 enables them. The ordinary latch retains two bits;
CHR capacities above 32 KiB retain four. Only physically connected bank lines
affect reads, so legacy latch values 2/3 remain valid with smaller CHR capacities.
CHR-RAM is supported as an 8 KiB extension with a fixed physical bank.
Reference: https://www.nesdev.org/wiki/CNROM
Submappers: https://www.nesdev.org/wiki/NES_2.0_submappers

NES 2.0 byte 10 must declare zero RAM or exactly 2 KiB volatile PRG-RAM (5).
Byte 11 must declare zero RAM with CHR-ROM, or exactly 8 KiB volatile CHR-RAM (7)
without CHR-ROM. Unsupported memory sizes, submappers, NVRAM, four-screen
mirroring, truncated data and declared Misc. ROMs are rejected. An iNES header
with explicit PRG-RAM size is rejected because its 8 KiB units cannot describe
the Namcot RAM: use NES 2.0. Trainers require declared PRG-RAM and are installed
at $7000. The M50805 speech chip and Mapper 185 protection remain unsupported;
security diode electrical effects are not modeled.

States without PRG-RAM keep the old five-byte Windows layout (latch plus fixed
32-bit little-endian mirroring). New PRG-RAM states append 2048 bytes. Invalid
or truncated loads leave the mapper intact. States from the formerly unsupported
PRG-RAM configuration lack that payload and are rejected. Complete emulator
initialization selects latch zero and preserves cartridge RAM; this does not
model the console's electrical warm reset. Synthetic tests do not retest or
establish commercial game compatibility ratings.

# Mapper 4 regression tests

```powershell
cmake --build build --target mapper004-tests -j 4
ctest --test-dir build -R '^mapper004' --output-on-failure
```

The synthetic suite checks all bank register values and PRG/CHR window boundaries,
CHR inversion and even 2 KiB banks, ROM write protection, PRG-RAM enable/protect,
MMC6's 1 KiB RAM mirrors and every combination of its half-chip permissions,
fixed mirroring, four-screen memory and its state restore, trainers, reset,
invalid configurations and atomic mapper state loading. CPU tests exercise CLI,
SEI, PLP, RTI, branch polling (including page crossing), late IRQs and
pending-request persistence. Console failures roll
back the previously serialized state. Mappers 1/2/3 remain separate regressions.

For *Dragon Quest IV (Unl)* (CRC32 `D78638EC`), the loader redirects the
reset call at `$F460` to `$C790` in memory. This selects PRG bank 1 before
the first call to `$B268`, even when battery RAM starts at zero. The test
checks the title screen with empty RAM and each optional read-only save input.

```powershell
bin/mapper004-tests.exe --dq4 "Dragon Quest IV (Unl).zip" "battery/D78638EC.sav"
```

When present, seven local ROMs from `nestest/blarg` are registered in CTest:
`1-clocking`, `2-details`, `3-A12_clocking`, `4-scanline_timing`, `5-MMC3`,
`6-MMC3_alt`, and `6-MMC6`. The two variant ROMs are copied into test directories
and given NES 2.0 headers selecting NEC/MMC6 respectively; source ROMs are intact.
Results use the $6000 test protocol, or the final nametable text for MMC6, whose
RAM does not occupy $6000. These tests passed; game ratings are not inferred.

Mapper 4 accepts power-of-two PRG sizes from 16 to 512 KiB and CHR-ROM from 8 to
256 KiB, or fixed-capacity 8 KiB CHR-RAM. NES 2.0 selects submappers 0 through 5:
Sharp MMC3, MMC6, hard-wired mirroring, MC-ACC, NEC MMC3, and T9552. Unsupported
submappers, RAM sizes, mixed volatile/nonvolatile PRG memory, CHR-NVRAM, Misc.
ROMs and truncated images are rejected. Regular PRG-RAM/NVRAM capacities are
0/8 KiB; MMC6 requires 1 KiB. Battery-backed memory participates in save states;
automatic .sav persistence now covers the declared 8 KiB MMC3 or 1 KiB MMC6 NVRAM.
Ambiguous iNES headers retain the MMC3 interpretation and historical 8 KiB RAM
default; use NES 2.0 to identify MMC6/MC-ACC/NEC/T9552 explicitly.

MMC6 uses $8000 bit 5 and the four $A001 permission bits. A disabled half reads
zero only if the other half is readable; with neither half readable, reads are
open bus. Disabling bit 5 clears permissions and prevents writes to $A001.
The zero-reload IRQ distinction follows the alternate behavior exercised by
the MMC6 and NEC tests. MC-ACC counts falling A12 edges through a divide-by-eight
prescaler; $C001 resets that prescaler. T9552 powers on with pattern zero and
implements all PRG/CHR scrambling patterns selected in $5000-$5FFF, using
Mapper 4.5's file order (pattern 2 is unscrambled).

The PPU exposes address changes from $2006/$2007 and separately presents the
rendering fetch address before data consumption, including the aborted CHR
fetch on the visible idle dot. This prevents extra inter-scanline clocks when
background uses $1000. IRQ polling belongs to CPU instruction cycles; accepting
an interrupt does not acknowledge the mapper. The default MMC3 A12 filter still
requires three M2 falling edges while low, including during DMA.

Default mapper payloads retain the legacy 8219-byte Windows layout with explicit
little-endian integers and canonical boolean bytes. The newly supported MMC6,
MC-ACC and T9552 append two, one and one variant bytes respectively. Four-screen
adds 2048 cartridge nametable bytes while keeping the PPU's existing 2 KiB CIRAM
state. Old four-screen states and old states for previously misidentified variants
lack the required data and are rejected. Complete initialization preserves the
cartridge RAM and selects deterministic banks; it is not electrical warm reset.
The consecutive-$C001 silicon reload glitch is not modeled by this revision.

The earlier MMC3 review recorded failures in `4-jitter`, `6-irq_flag_timing`,
`5-branch_delays_irq` and `2-nmi_and_brk`. All four subsequently passed
individually. The MMC3 synthetic branch tests now check the stacked return
address for both immediate and deferred interrupts.

References: https://www.nesdev.org/wiki/MMC3,
https://www.nesdev.org/wiki/MMC6,
https://www.nesdev.org/wiki/NES_2.0_submappers,
https://www.nesdev.org/wiki/T9552,
https://www.nesdev.org/wiki/PPU_rendering,
https://www.nesdev.org/wiki/CPU_interrupts

# Mapper 189 regression tests

Checks 32 KiB PRG switching, both data nibbles, independent MMC3 CHR banking,
mirroring, IRQs, reset, save states, and cartridge loading. Generated mapper 187
fixtures verify that unrelated ROMs keep their declared mapper.

```powershell
cmake --build build --target mapper189-tests
ctest --test-dir build -R '^mapper189$' --output-on-failure
```

Optionally pass a game ROM/ZIP as a second argument. It runs 6,000,000 CPU cycles
and checks that video contains more than four colors. This is a boot smoke test,
not a complete gameplay test. The SF II payload CRC `96CE586E` with an old iNES
mapper 187 header is corrected to mapper 189 during loading; the source file is
unchanged.

# Mapper 7 regression tests

```powershell
cmake -S . -B build -DFETCHCONTENT_UPDATES_DISCONNECTED=ON
cmake --build build --target mapper007-tests -j 4
ctest --test-dir build -R '^mapper007$' --output-on-failure
```

Generated ROMs and direct mapper tests cover every register value at PRG window
boundaries, power-of-two PRG capacities from 16 through 512 KiB, both linear and
exponent/multiplier NES 2.0 sizes, ignored bits and the oversized bit-3 extension.
iNES and NES 2.0 submappers 0/1 have no conflicts; submapper 2 ANDs the written
value with the ROM byte at the write address in the bank selected before that
write. Sequential conflicts use different bytes in different banks.

Console tests check all 8 KiB of CHR-RAM, background/sprite reads, both CIRAM
pages and all four single-screen nametable aliases, open bus without PRG-RAM,
state restoration and rollback after invalid/truncated console loads.
Mapper states retain the previous Windows five-byte layout (bank followed by
32-bit little-endian mirroring). Invalid bank/page values and every truncated
mapper payload length fail without modifying the mapper.

Standard AxROM has up to 256 KiB PRG, fixed 8 KiB CHR-RAM and no PRG-RAM.
16 KiB mirrored PRG is retained as a compatibility extension; 512 KiB uses bit 3.
Non-power-of-two sizes and larger PRG, CHR-ROM, four-screen, battery and trainers
are rejected. NES 2.0 additionally requires submapper 0/1/2, no PRG RAM/NVRAM,
exactly 8 KiB volatile CHR-RAM and no Misc. ROMs. Legacy iNES byte 8 is ignored
and does not create PRG-RAM or select a submapper.

Complete emulator initialization selects bank zero and the lower CIRAM page,
preserving cartridge CHR-RAM. This is not an electrical warm reset or a claim
that hardware powers on in a guaranteed bank. No game compatibility ratings
are inferred from the synthetic suite. See the [review in Portuguese](Mapper007Review.md).

Optional BB Car regression: append local `.nes` and/or `.zip` paths to
`mapper007-tests <fixture-directory>`. The legacy payload CRC `7F9C1DEC`
is recognized as fixed NROM with CHR-ROM and lower single-screen mirroring,
as described by the [dump author](https://cah4e3.shedevr.org.ru/dumping_2006.php).
Tests check ROM protection, fixed banks/mirroring, boot/video for 201 frames,
and console state restore. An unpacked `.nes` also tests rejection of changed
payload, incompatible flags, NES 2.0 and truncation. No commercial ROM data
is included; ordinary mapper 7 images with CHR-ROM remain rejected.

References: https://www.nesdev.org/wiki/AxROM,
https://www.nesdev.org/wiki/NES_2.0_submappers,
https://www.nesdev.org/wiki/NES_2.0

# Mapper 9 regression tests

```powershell
cmake -S . -B build -DFETCHCONTENT_UPDATES_DISCONNECTED=ON
cmake --build build --target mapper009-tests -j 4
ctest --test-dir build -R '^mapper009$' --output-on-failure
```

Generated ROMs cover power-of-two PRG capacities of 32/64/128 KiB and CHR-ROM
capacities from 8 through 128 KiB, iNES/NES 2.0 linear and exponent/multiplier
sizes, all register values, ignored bits, physical bank mirroring and the fixed
last three 8 KiB PRG banks. Unsupported sizes, submappers, mixed RAM/NVRAM,
four-screen, trainers, CHR-RAM, Misc. ROMs and truncated images are rejected.
An optional single 8 KiB external PRG-RAM/NVRAM chip may be declared explicitly.
NES 2.0 supplies exact sizes; iNES battery enables 8 KiB by default, or byte 8
may explicitly declare one unit. Without these declarations, there is no RAM.

Latch tests read every CHR address from both FD and FE initial states. The
triggering read uses the old bank; only subsequent reads use the new one.
The low window triggers only at $0FD8/$0FE8; the upper window uses the ranges
$1FD8-$1FDF/$1FE8-$1FEF. Peeks and writes do not change latches. Console tests
also check sprite reads, real versus debugger PPUDATA reads, both nametable
mirroring modes and Pattern Table viewer isolation.

Standard PxROM has no PRG-RAM: $6000-$7FFF remains open bus. An explicit external
RAM extension enables read/write there and persists it only if nonvolatile.
This models an additional chip; it does not emulate a complete PlayChoice-10.
R2NJ uses an 8208-byte mapper payload: registers, little-endian mirroring,
8192 bytes of external RAM (zero padding when absent), then one byte indicating
absent/volatile/nonvolatile memory. A configuration mismatch is rejected.
Register/latch/mirror values and every truncated mapper payload length are
validated before committing. Console tests verify restoration and rollback.

Complete initialization retains the existing bank-zero/FE-latch convention,
without claiming an electrical warm reset or guaranteed hardware power-up state.
The synthetic suite does not establish complete Punch-Out!! gameplay
compatibility. See the [review in Portuguese](Mapper009Review.md).

# Mapper 11 and 144 regression tests

[AGCI-50282](https://www.nesdev.org/wiki/INES_Mapper_144) shares the Color Dreams
bank registers. ROM drives D0 on writes, including at `$8000`. The remaining
bits use AND conflicts. Tests check both D0 values, CHR selection, explicit
mapper 144 headers and a mapper 11 image with the same sizes and a different CRC.
An optional [Death Race](https://nescartdb.com/profile/view/1223/death-race)
ZIP checks detection, visible video at frame 180 and save state restoration.

```sh
mapper011-tests mapper011-test-roms "Death Race (Unl) [!p].zip"
```


```powershell
cmake -S . -B build -DFETCHCONTENT_UPDATES_DISCONNECTED=ON
cmake --build build --target mapper011-tests -j 4
ctest --test-dir build -R '^mapper011$' --output-on-failure
```

Direct mapper tests exercise all 256 register values at PRG window boundaries,
all supported PRG/CHR capacities and fixed H/V mirroring. Generated iNES and
NES 2.0 ROMs verify AND conflicts against the current PRG bank at the written
address, including successive writes whose source banks contain different bytes.
Both PRG and CHR selection use the conflicted value. Bits 2/3 are for CIC lockout
defeat and do not change emulated banking or mirroring.

Standard Color Dreams supports up to 128 KiB each of PRG-ROM and CHR-ROM, with
32 KiB PRG and 8 KiB CHR windows and no PRG-RAM. Power-of-two capacities are
required. The pre-existing 16 KiB mirrored PRG and fixed 8 KiB CHR-RAM extensions
are retained. NES 2.0 accepts only submapper zero, no PRG RAM/NVRAM, and either
no CHR RAM with CHR-ROM or exactly 8 KiB volatile CHR-RAM without CHR-ROM.
Battery, trainers, four-screen, declared Misc. ROMs and truncated images fail.
Legacy iNES byte 8 is ignored; NES 2.0 linear and exponent/multiplier sizes
are exercised. No submapper assignments from mappers 2/3/7 are borrowed.

Mapper states retain the old two-byte physical bank layout. Every valid bank
combination restores; truncated or out-of-range states leave the mapper intact.
Console tests check ROM protection, all CHR-RAM bytes, sprite reads, H/V CIRAM
aliases, open bus without PRG-RAM, reset and rollback after failed state loads.

No-conflict variants such as the Free Fall prototype still need a verified
board/dump identification mechanism. Applying standard AND conflicts can break
those images, including ones that previously ran without conflicts. Mapper 144
variants are not implemented here. Complete initialization selects bank zero;
this is not an electrical warm reset or a hardware power-up guarantee.
Synthetic tests do not establish commercial gameplay compatibility.
See the [review in Portuguese](Mapper011Review.md).

References: https://www.nesdev.org/wiki/INES_Mapper_011,
https://www.nesdev.org/wiki/Bus_conflict,
https://www.nesdev.org/wiki/NES_2.0_submappers

# Mappers 202 and 212

Both multicart boards latch CPU address bits on writes to `$8000–$FFFF`,
ignoring the written data. Mapper 202 selects an 8 KiB CHR bank and either
repeats a 16 KiB PRG bank or maps it followed by the next bank; A0 controls
mirroring. The supported 56 KiB CHR image contains seven banks. For an
out-of-range selection, the emulator uses modulo mirroring as Mesen does;
that behavior is a compatibility assumption, not a verified wiring claim.

Mapper 212 selects an 8 KiB CHR bank and either repeats a 16 KiB PRG bank or
selects an aligned 32 KiB pair; A3 controls mirroring. Reads in `$6000–$7FFF`
return inverse A4 on D7, preserve open bus on D4–D6, and expose zero on the
four menu solder-pad bits. Other solder-pad configurations are not yet
selectable. Both implementations accept up to 128 KiB PRG and 64 KiB CHR,
and provide fixed 8 KiB CHR-RAM as a compatibility extension. Unsupported
RAM/battery/trainer/four-screen NES 2.0 variants are rejected.

```powershell
cmake --build build-headless --target mapper202-tests mapper212-tests -j 4
ctest --test-dir build-headless -R '^mapper(202|212)$' --output-on-failure
# Optional: provide locally owned ROMs; none are distributed with these tests.
./build-headless/bin/mapper202-tests.exe '<mapper202.zip>'
./build-headless/bin/mapper212-tests.exe '<mapper212.zip>'
```

The synthetic tests exercise banking, address decoding, mirroring, CHR
protection, bus behavior, reset, save/load and rejected images. With the
locally provided 150-in-1 Mapper 202 image (payload CRC `E92821D0`) and
10000000-in-1 Mapper 212 image (payload CRC `2B1679F0`), the optional tests
ran 360 frames, selected the second menu item and restored a save state.
Visual inspection showed the Mapper 202 selection reaching Galaxian and the
Mapper 212 selection reaching Battle City. Complete playthroughs have not
been verified.

References: [Mesen Mapper 202 implementation](https://github.com/SourMesen/Mesen2/blob/master/Core/NES/Mappers/Unlicensed/Mapper202.h),
[NESdev Mapper 212](https://www.nesdev.org/wiki/INES_Mapper_212).

## Mapper 164 (PEC-9588 / CY2000-3)

`mapper164-tests` covers the [Mapper 164 registers](https://www.nesdev.org/wiki/INES_Mapper_164),
16 and 32 KiB PRG banking, mirroring, and the 1 bpp mode that captures A0 and
A9 on the rising edge of PPU A13. The board supports 8 KiB CHR RAM. Legacy
iNES images default to mirrored 2 KiB work RAM and a 512-byte 93C66 EEPROM
even when the battery flag is clear. NES 2.0 submapper 0 accepts zero, 2 or
8 KiB of work RAM and an optional 512-byte EEPROM declared as PRG NVRAM.

Only the EEPROM is exported to battery files. Tests exercise write protection,
byte and bulk operations, sequential reads across the end of memory and a
save state during both serial writes and reads. Invalid serial states must
leave the mapper unchanged. Programming completes immediately without
simulating the chip's busy time.

Pass optional Mapper 164 ROMs or ZIP archives to `mapper164-tests` to check
video at frame 240 and compare the serialized state after replaying 60 frames
from frame 180. The test runs in memory without loading or writing battery files.

```sh
mapper164-tests "Darkseed (Unl).zip" "Final Fantasy V (Unl).zip"
```

Local ZIP checks reached the bedroom in Darkseed (CRC32 `0878A7EE`) and
the playable village in Final Fantasy V (`56A0D271`). In-game saves and
full playthroughs remain unverified.

## Mapper 244 (C&E Decathlon)

`mapper244-tests` checks all 256 write values against the independent PRG and
CHR bank permutations used by [Decathlon](https://www.nesdev.org/wiki/INES_Mapper_244).
Writes at `$8000-$FFFF` select a 32 KiB PRG bank when D3 is clear or an 8 KiB
CHR bank when D3 is set. Both banks start at zero. Mirroring follows the header.
The loader accepts iNES and NES 2.0 submapper 0, with power-of-two capacities
of 32–128 KiB PRG-ROM and 8–64 KiB CHR-ROM, without cartridge RAM.

The optional ZIP test checks video after 180 frames and compares the console
state after replaying 60 frames from the same snapshot.

```sh
mapper244-tests "Decathlon (Unl).zip"
```

## Mapper 228 (Active Enterprises)

`mapper228-tests` exercises both [documented cartridges](https://www.nesdev.org/wiki/INES_Mapper_228)
using synthetic iNES and NES 2.0 images. Cheetah Men II uses 256 KiB PRG and
128 KiB CHR. Action 52 uses 1536 KiB PRG and 512 KiB CHR. Its three PRG chips
occupy slots 0, 1 and 3. Slot 2 leaves the CPU bus open. Neither board has
expansion RAM at $4020.

Tests cover every latch address and all four CHR data values, 16 and 32 KiB PRG
modes, mirroring, CHR ROM protection, open bus, reset, state restoration and
invalid images. A local Cheetah Men II ZIP (CRC32 `9AB274AE`) reached gameplay
and responded to controls. Action 52 was tested with synthetic data only.

# Sachen and UNIF

This suite covers mappers 79, 143, 147 (72-pin latch), and 150, as well as UNIF loading for these boards and CNROM.

The Sachen ZIPs reported as invalid iNES are actually UNIF images named `.nes`.
The loader detects their signature and supports MAPR board names `CNROM`
(mapper 3), `BNROM` and `NINA-001/002` (mapper 34), `SA-016-1M` (mapper 79), `22211` (mapper 132),
`SA-NROM` (mapper 143), `TC-U01-1.5M` (mapper 147, 72-pin latch),
and `Sachen-74LS374N` (mapper 150).
Optional `UNL-`/`NES-`/`HVC-` prefixes, case and outer whitespace are normalized. Other UNIF
boards are rejected with their board name. Native `.unf`/`.unif` files and these
extensions inside ZIPs are supported as well.

The parser bounds-checks chunks, rejects duplicates/gaps in ROM chip indices,
orders PRG/CHR chips by hexadecimal index, validates MIRR per board and refuses
unsupported versions, RAM/battery configurations and capacities. NAME and other
unrecognized metadata are skipped. Optional checksum chunks are not verified.
PRG/CHR data is normalized in memory to NES 2.0; CRC32 uses only the normalized
PRG+CHR payload, so filenames and UNIF metadata do not affect game identification.
Original files are never rewritten.

[Mapper 143](https://www.nesdev.org/wiki/INES_Mapper_143) uses fixed 16/32 KiB
PRG-ROM and 8 KiB CHR-ROM with horizontal or vertical mirroring. Reads where
`(address & $E100) == $4100` invert A0-A5 and preserve D6-D7 from the CPU bus.
The optional boot test accepts the Dancing Blocks SA-NROM ZIP directly.

Mapper 79 decodes writes with `(address & $E100) == $4100`, using data bit 3
for PRG and bits 0-2 for CHR. No extra CNROM-style register is added at $8000.
The mapper 147 72-pin latch decodes `(address & $4103) == $4102`, using bit 2
for PRG and bits 3-6 for CHR; writes in the ROM mirror apply AND conflicts.
Both support 32/64 KiB PRG-ROM, fixed H/V mirroring, read-only CHR and no PRG-RAM.
CHR capacities are 8-64 KiB for mapper 79 and 8-128 KiB for mapper 147.
The 60-pin mapper 147 JV001 arithmetic/protection circuit and 128 KiB PRG
configuration are explicitly unsupported. Two-byte bank states reuse the
validated mapper 11 implementation and its initialization convention.

Mapper 150 uses an index/data pair decoded by `$C101 == $4100/$4101`. All eight
registers retain/read three bits; read bits 3-7 remain open bus. Tests exercise
every register value, all CPU register-address aliases, PRG/CHR bank masks,
state validation/rollback and all four CIRAM arrangements through the PPU.
The L-shaped arrangement is `[0,0,0,1]`; the existing MirrorMode enum values
were preserved by appending the new mode. The new mapper payload is nine bytes
(index plus eight registers), with mirroring derived from register 7.
Supported PRG capacities are 32/64/128 KiB and CHR capacities are 8-64 KiB.
The implemented solder pad connects CPU D2; the alternate Vcc setting and
mapper 243 are not included. UNIF requires mapper-controlled `MIRR=5` for this
board and still rejects that mode for fixed-mirroring boards.
CNROM UNIF maps to NES 2.0 mapper 3 submapper 2, including AND bus conflicts.
The 75 Bingo payload `D04A40E6` is an exception: its bank writes require
submapper 1 (no bus conflicts), selected only for that exact UNIF payload.

```powershell
cmake -S . -B build -DFETCHCONTENT_UPDATES_DISCONNECTED=ON
cmake --build build --target sachen-tests -j 4
ctest --test-dir build -R '^sachen$' --output-on-failure
```

To add a boot check for one or more local ROMs, pass their paths after the fixture directory:

```powershell
./bin/sachen-tests.exe build/sachen-test-roms 'C:/ROMs/Challenge of the Dragon (Sachen).zip' 'C:/ROMs/Galactic Crusader (Sachen).zip'
```

Optional ROM/ZIP paths after the fixture directory run a 6,000,000-cycle boot
smoke test, checking visible video and a full console save/load round trip.
The user's seven archives each reached 201 frames and passed state restoration:

| Archive title | MAPR | PRG / CHR | Canonical CRC32 |
| --- | --- | --- | --- |
| Challenge of the Dragon (Sachen) | TC-U01-1.5M | 64 / 128 KiB | `7DD0AFC8` |
| Galactic Crusader (Sachen) | SA-016-1M | 32 / 32 KiB | `3F2450EA` |
| Master Chu & The Drunkard Hu (Sachen) | SA-016-1M | 32 / 32 KiB | `EB4CCA31` |
| 2-in-1 Cosmo Cop + Cyber Monster (Sachen) | Sachen-74LS374N | 64 / 64 KiB | `73FB55AC` |
| 2-in-1 Tough Cop + Super Tough Cop (Sachen) | Sachen-74LS374N | 64 / 64 KiB | `DDCBDA16` |
| 75 Bingo (Sachen-English) | CNROM | 32 / 32 KiB | `D04A40E6` |
| Auto-Upturn (Sachen) | Sachen-74LS374N | 32 / 64 KiB | `47918D84` |

These results verify loading and startup, not complete gameplay. The Color Dreams
releases are different board variants; the Sachen images must not be forced to
mapper 11 or fixed by replacing only the first four header bytes.
The emulator build completed and all 15 registered CTest checks passed after
adding this support; real-archive smoke tests were run separately.

References: https://www.nesdev.org/wiki/UNIF,
https://www.nesdev.org/wiki/UNIF_to_NES_2.0_Mapping,
https://www.nesdev.org/wiki/INES_Mapper_079,
https://www.nesdev.org/wiki/INES_Mapper_147,
https://www.nesdev.org/wiki/INES_Mapper_150

# Mapper 71 regression tests

These tests use generated ROMs to check bank switching, address boundaries,
CHR-RAM, mirroring, reset, save states, cartridge loading, and the absence of
bus conflicts. No game ROM is required.

Run from the repository root after configuring CMake:

```powershell
cmake --build build --target mapper071-tests
ctest --test-dir build -R '^mapper071$' --output-on-failure
```

## PPU sprite overflow

This regression checks eight versus nine or more sprites, both sprite sizes,
background-only and sprite-only rendering, disabled rendering, status reads,
and pre-render clearing, with Unlimited Sprites both enabled and disabled.
It does not check cycle accuracy or the hardware's diagonal overflow bug.
It also checks that the background pipeline continues while only sprites are
enabled, comparing pixels after re-enabling the background mid-scanline.

```powershell
cmake --build build --target ppu-sprite-overflow-tests
ctest --test-dir build -R '^ppu-sprite-overflow$' --output-on-failure
```

## Event waits

This headless SDL test checks timeout behavior, wakeup on pending and newly
arriving events, and event retention for `Window::pollEvents()`. It does not
measure CPU usage or validate the full Engine loop on a graphics driver.

Run from the repository root after configuring CMake:

```powershell
cmake --build build --target event-wait-tests
ctest --test-dir build -R '^event-wait$' --output-on-failure
```

## SDL3 integration

`audio-manager-tests` controls the real SDL audio stream with the dummy device
paused, so queue assertions do not depend on playback timing. It checks that
100 ms of unplayed audio survives the next frame, playback waits for a 50 ms
reserve after clearing, and underruns and repeated menu pauses rebuild that
reserve before resuming.

```powershell
cmake --build build --target audio-manager-tests
ctest --test-dir build -R '^audio-manager$' --output-on-failure
```

`sdl3-integration-tests` exercises the real Window, debug viewers, ImGui SDL3
backends and AudioManager using SDL's dummy video/audio drivers and software
renderer. It checks memory callback bounds, read-only memory, all six viewers,
ImGui context restoration, keyboard isolation between windows, routing of two
virtual gamepads while ignoring a third, hotplug removal, event handling, audio
queueing/clearing/reopening, and destruction before SDL shutdown.
It also runs a synthetic NES cartridge on the emulation thread while presenting
frames on the main thread, checks synchronization after exceptions, and tests
the Display menu filters and recovery from an unavailable renderer.

```powershell
cmake --build build --target sdl3-integration-tests
ctest --test-dir build -R '^sdl3-integration$' --output-on-failure
```

CTest supplies the dummy driver environment and an isolated working directory.
These tests do not validate physical controllers, audible output, GPU drivers,
or interactive fullscreen behavior.

To exercise the installed renderers on a desktop, run the optional test below
from the repository root. It opens a window and switches drivers using the
Display menu. It checks the active driver, window dimensions, VSync and filter.
Use a separate working directory because this test saves its renderer choice.
A driver compiled into SDL but unavailable on the machine will fail this test.

```powershell
New-Item -ItemType Directory -Force build/renderer-test | Out-Null
Push-Location build/renderer-test
try { ../../bin/sdl3-integration-tests.exe --renderers } finally { Pop-Location }
```

The headless `ppu-raster` test compares CPU and layered output, including
sprite priority, mid-frame palette changes, Zapper, Sprite 0 Hit and restoring
partial frames with a different output mode.

On a Windows desktop with DirectX 12, use the same isolated working directory
as above and replace `--renderers` with `--gpu`. This switches the GPPU on
through the menu, reads back six GPU frames for exact comparison with CPU
colors and scanlines, then compares all five shader presets against Direct3D 11
at native and cropped sizes. The RGB tolerance is four levels per channel
with a mean absolute error of at most 0.001 on the 0-255 scale. It also checks
failed preset loads, shader selection and renderer restoration.

## APU output suppression

Compares normal and suppressed output over 60,000 CPU cycles, checking channel
state, DMC requests and stalls, frame and DMC IRQs, audio resumption, pending
sample clearing, and the user's muted sound preference. Also checks that
transition-related queue clearing preserves the APU state and filters.

Run from the repository root:

```powershell
cmake --build build --target apu-output-suppression-tests
ctest --test-dir build -R '^apu-output-suppression$' --output-on-failure
```

### Mapper 58

`mapper058-tests` covers all 256 address-latch values across the CPU write window, both PRG modes, CHR banks, mirroring, CHR RAM, reset, cartridge validation, and state restoration and rollback. An optional ROM path runs the multicart through its introduction and menu for 900 frames, starts a game, and verifies a save-state round trip:

```sh
cmake --build build-headless --target mapper058-tests
./build-headless/bin/mapper058-tests.exe '<mapper58.zip>'
```

The locally tested 118-in-1 image has payload CRC `7D3901DA`; its menu and Lode Runner title were observed. The implementation uses the full `$8000-$FFFF` write window and initial mapping used by [Mesen's Mapper 58](https://github.com/SourMesen/Mesen2/blob/master/Core/NES/Mappers/Unlicensed/Mapper58.h). CHR RAM is supported as a compatibility extension. Complete games remain to be tested manually.

### Mapper 51

`mapper051-tests` checks all bank and mode combinations, the `$6000-$7FFF` ROM window, register writes, mirroring, CHR RAM, reset, state restoration and rollback, and rejected headers. An optional ROM or ZIP runs 360 frames, moves the menu selection, presses Start and verifies video, a mapper change and save-state restoration:

```sh
cmake --build build-headless --target mapper051-tests
./build-headless/bin/mapper051-tests.exe '<mapper51.zip>'
```

The local 11-in-1 Ball Games image has payload CRC `1B177D1E`; the menu and Lunar Ball title were observed. The implementation follows [Mesen's BMC51](https://github.com/SourMesen/Mesen2/blob/master/Core/NES/Mappers/Unlicensed/Bmc51.h), including the `$C000-$DFFF` mode update. It accepts iNES and NES 2.0 submapper 0, with power-of-two PRG sizes up to 512 KiB and 8 KiB CHR RAM; other board variants and mislabeled CHR-ROM dumps are not supported. Full playthroughs remain to be tested.

### Mapper 211 (J.Y. Company)

`mapper211-tests` covers conventional and extended CIRAM mirroring, per-nametable CHR-ROM selection, `$3000` mirrors, CHR latch transitions, register decoding, malformed headers and save-state rollback. The optional ROM argument executes 600 frames, presses Start and verifies video and save-state restoration:

```sh
cmake --build build-headless --target mapper211-tests
./build-headless/bin/mapper211-tests.exe '<mapper211.zip>'
```

The local Donkey Kong Country 4 and Tiny Toon Adventures 6 dumps (payload CRCs `1BA42CE0` and `062DCB6D`) showed title/intro screens and restored states. Full games were not tested. Mapper 211 follows the modern [NESdev J.Y. ASIC description](https://www.nesdev.org/wiki/INES_Mapper_211), including register-controlled rather than forced extended mirroring. The implementation currently accepts iNES or NES 2.0 submapper 0 with power-of-two PRG/CHR ROM sizes up to 512 KiB each, no PRG RAM, no CHR RAM, no trainer and no battery. It reuses the Mapper 90 banking and IRQ core; full hardware timing and larger outer PRG banks remain to be verified.
